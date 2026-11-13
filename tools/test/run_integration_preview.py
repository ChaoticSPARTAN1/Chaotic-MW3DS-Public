"""Run an isolated preview test; never cleans an existing SD directory."""
from pathlib import Path
import argparse, datetime, hashlib, json, os, re, shutil, subprocess, sys, tempfile

ROOT = Path(__file__).resolve().parents[2]
APP = "chaotic-mw3ds-integration"

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("case")
    p.add_argument("--data", required=True, type=Path)
    p.add_argument("--start", default="Balmora")
    p.add_argument("--save", action="append", default=[], type=Path)
    p.add_argument("--draw", action="store_true")
    p.add_argument("--audio", action="store_true", help="Advance DSP channels and capture a private WAV")
    p.add_argument("--settings", type=Path, help="Copy a settings profile into the new fixture")
    p.add_argument("--guidebook", type=Path, help="Read-only guidebook pack for a fresh test fixture")
    p.add_argument("--disabled-esp", action="append", default=[])
    p.add_argument("--timeout", type=int, default=240)
    p.add_argument("--exe", type=Path, default=ROOT / "build/native/mw3ds-native.exe")
    p.add_argument("--app", choices=[APP, "mw3ds"], default=APP,
                   help="Use mw3ds only for a read-only baseline executable comparison in a fresh fixture")
    args = p.parse_args()
    case = ROOT / "tools/test/cases" / (args.case + ".txt")
    text = case.read_text(encoding="utf-8-sig")
    m = re.search(r"(?m)^# start:\s*(.+)", text)
    start = m.group(1) if m else args.start
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    # Windows fopen also creates '<save>.tmp'. Keep fixtures short enough for
    # its legacy path limit, including long story checkpoint names.
    runs = ROOT.parent / "it-runs"
    runs.mkdir(exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix=stamp+'-', dir=runs))
    app = run / "sd/3ds" / args.app
    app.mkdir(parents=True, exist_ok=False)
    (app / "autoinput.txt").write_text(text, encoding="utf-8")
    (app / "start.txt").write_text(start, encoding="utf-8")
    for save in args.save:
        shutil.copy2(save, app / save.name)
    if args.settings:
        shutil.copy2(args.settings, app / 'settings.txt')
    if args.disabled_esp:
        assert all(re.fullmatch(r'[a-zA-Z0-9_-]+', value) for value in args.disabled_esp)
        (app / 'disabled-esps-default.txt').write_text('\n'.join(args.disabled_esp)+'\n')
    # A protected old-app sentinel proves even the native preview's writes are isolated.
    sentinel = run / "sd/3ds" / ("mw3ds" if args.app == APP else APP) / "save.json"
    sentinel.parent.mkdir(parents=True)
    sentinel.write_bytes(b"PRIMARY APP MUST STAY UNCHANGED\n")
    if args.guidebook:
        target=run/'sd/3ds/mw3ds/guidebook';target.parent.mkdir(parents=True,exist_ok=True)
        quote=lambda v: "'"+str(v).replace("'","''")+"'"
        subprocess.run(['powershell','-NoProfile','-Command','New-Item -ItemType Junction -Path '+quote(target)+' -Target '+quote(args.guidebook.resolve())+' -ErrorAction Stop | Out-Null'],check=True)
    env = os.environ.copy()
    env.update(NATIVE_SD=str(run / "sd"), MW3DS_DATA=str(args.data.resolve()),
               NATIVE_DRAW="1" if args.draw else "0", MW3DS_FAILFAST="1")
    env.pop('NATIVE_AUDIO', None)
    if args.audio:
        env['NATIVE_AUDIO'] = str(app / 'smoke-audio.wav')
    with (run / "stdout.txt").open("w") as out:
        try:
            proc = subprocess.run([str(args.exe.resolve())], cwd=ROOT,
                                  env=env, stdout=out, stderr=subprocess.STDOUT, timeout=args.timeout)
            code = proc.returncode
        except subprocess.TimeoutExpired:
            code = -999
    logpath = app / "log.txt"
    log = logpath.read_text(errors="replace") if logpath.exists() else ""
    counts = {
        "expectPass": len(re.findall(r"expect: PASS", log)),
        "expectFail": len(re.findall(r"expect: FAIL", log)),
        "driverFail": len(re.findall(r"drive: FAIL|drive: stuck .*warped|drive: crosshair miss", log)),
        "monitors": len(re.findall(r"monitor: ", log)),
        "loadSaveErrors": len(re.findall(r"world: failed to load|zfile: .*inflate failed|save: .*FAILED|save: serialization failed", log)),
        "scriptErrors": len(re.findall(r"script error|Lua .* (?:onUpdate|onInit|timer):|autoinput: .*not understood|unknown action", log)),
    }
    ended = "autoinput: end" in log
    protected = sentinel.read_bytes() == b"PRIMARY APP MUST STAY UNCHANGED\n"
    passed = code == 0 and ended and protected and not any(counts[k] for k in counts if k != "expectPass")
    result = {"case": args.case, "executable": str(args.exe.resolve()), "app": args.app,
              "passed": passed, "exitCode": code, "ended": ended,
              "primarySentinelUnchanged": protected, **counts, "run": str(run),
              "logSha256": hashlib.sha256(logpath.read_bytes()).hexdigest() if logpath.exists() else None}
    result['audioCaptured'] = args.audio and (app / 'smoke-audio.wav').exists()
    result['settingsCopied'] = args.settings is not None
    result['streaming'] = {
        'backgroundLoads': len(re.findall(r'world: streamed ', log)),
        'synchronousLoads': len(re.findall(r'world: loading .* now', log)),
        'backgroundLoadMs': [int(x) for x in re.findall(r'world: streamed .*? in (\d+) ms', log)],
        # "objects out of memory (..., changes kept)" is the normal refs eviction
        # log in World::unloadRefs, not an allocation failure.
        'referenceCellEvictions': len(re.findall(r'objects out of memory',log)),
        'memoryPressureEvents': len(re.findall(r'background load ran out of memory|cannot allocate|inflate failed \(-4\)', log)),
        'textureReadErrors': len(re.findall(r'cell: texture failed:', log)),
        'streamingMonitors': len(re.findall(r'monitor: .*?(?:freed and loaded|stream|leak)', log)),
    }
    (run / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result))
    if not passed:
        print("\n".join(s for s in log.splitlines() if re.search(r"FAIL|monitor:|not understood|unknown action", s))[-7000:])
    return 0 if passed else 1

if __name__ == "__main__":
    raise SystemExit(main())
