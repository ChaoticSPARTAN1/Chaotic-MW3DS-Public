"""Isolated ARM/CIA-content smoke test. Requires an existing local Azahar install."""
from pathlib import Path
import argparse, datetime, hashlib, importlib.util, json, re, shutil, subprocess, time

ROOT = Path(__file__).resolve().parents[2]

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--emulator-source', type=Path, required=True)
    p.add_argument('--data', type=Path, required=True)
    p.add_argument('--case', default='integration-arm-smoke')
    p.add_argument('--settings', type=Path)
    p.add_argument('--save', type=Path, action='append', default=[])
    p.add_argument('--dsp-firmware', type=Path, help="Owner's local DSP dump for private audio testing; never packaged")
    p.add_argument('--disable-hud-cache', action='store_true', help='Run the reference HUD drawing path')
    p.add_argument('--timeout', type=int, default=360)
    p.add_argument('--app',choices=('chaotic-mw3ds-integration','chaotic-mw3ds-guidebook','chaotic-mw3ds-nov12','mw3ds'),default='chaotic-mw3ds-integration')
    p.add_argument('--cia',type=Path,default=ROOT/'build/Chaotic-MW3DS-Integration-Test.cia')
    p.add_argument('--guidebook',type=Path,help='Read-only guidebook pack for this fresh emulator fixture')
    args = p.parse_args()
    run = ROOT.parent / 'ie-runs' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    emu = run / 'emu'; emu.mkdir(parents=True, exist_ok=False)
    for f in args.emulator_source.iterdir():
        if f.is_file(): shutil.copy2(f, emu / f.name)
    shutil.copytree(args.emulator_source / 'plugins', emu / 'plugins')
    config = emu / 'user/config'; config.mkdir(parents=True)
    ini = (args.emulator_source / 'user/config/qt-config.ini').read_text(encoding='utf-8-sig')
    # Portable user/ is local to this fresh emulator. Remove custom storage overrides.
    for name in ('nand_directory', 'sdmc_directory'):
        ini = re.sub(r'(?m)^'+name+r'=.*$', '', ini)
        ini = re.sub(r'(?m)^'+name+r'\\default=.*$', name+r'\\default=true', ini)
    (config / 'qt-config.ini').write_text(ini, encoding='utf-8')
    app = emu / 'user/sdmc/3ds' / args.app; app.mkdir(parents=True)
    normal = emu / 'user/sdmc/3ds/mw3ds'; normal.mkdir(exist_ok=True)
    protected=normal if app!=normal else emu/'user/sdmc/3ds/chaotic-mw3ds-integration'
    protected.mkdir(exist_ok=True)
    if args.dsp_firmware:
        shutil.copy2(args.dsp_firmware, emu / 'user/sdmc/3ds/dspfirm.cdc')
    (protected / 'save.json').write_text('OTHER APP MUST STAY UNCHANGED\n')
    # New junction only: never removes or changes the source data.
    def ps_literal(value): return "'" + str(value).replace("'", "''") + "'"
    ps = ('New-Item -ItemType Junction -Path ' + ps_literal(normal / 'data')
          + ' -Target ' + ps_literal(args.data.resolve()) + ' -ErrorAction Stop | Out-Null')
    subprocess.run(['powershell', '-NoProfile', '-Command', ps], check=True)
    if args.guidebook:
        ps=('New-Item -ItemType Junction -Path '+ps_literal(normal/'guidebook')+' -Target '+ps_literal(args.guidebook.resolve())+' -ErrorAction Stop | Out-Null')
        subprocess.run(['powershell','-NoProfile','-Command',ps],check=True)
    script = (ROOT / 'tools/test/cases' / (args.case+'.txt')).read_text(encoding='utf-8-sig')
    start = re.search(r'(?m)^# start:\s*(.+)', script)
    (app / 'start.txt').write_text((start.group(1) if start else 'Balmora')+'\n')
    if args.case != 'integration-arm-smoke':
        script += '\n.2 0 0 0 0 SCREEN:gamemenu\n.3 0 0 0 0 TAP:160:208\n1 0 0 0\n'
    (app / 'autoinput.txt').write_text(script,encoding='utf-8')
    if args.disable_hud_cache: (app / 'disable-hud-cache').touch()
    if args.settings: shutil.copy2(args.settings,app/'settings.txt')
    for save in args.save: shutil.copy2(save,app/save.name)
    spec = importlib.util.spec_from_file_location('cia_check', ROOT / 'tools/build/check-home-banner.py')
    check = importlib.util.module_from_spec(spec); spec.loader.exec_module(check)
    content, _ = check.cia_exefs(args.cia.read_bytes())
    cxi = run / 'integration.cxi'; cxi.write_bytes(content)
    info = subprocess.STARTUPINFO(); info.dwFlags |= subprocess.STARTF_USESHOWWINDOW; info.wShowWindow = 0
    proc = subprocess.Popen([str((emu / 'azahar.exe').resolve()), str(cxi.resolve())], cwd=emu,
                            startupinfo=info, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    logpath = app / 'log.txt'; log = ''
    emulogpath = emu / 'user/log/azahar_log.txt'
    hardfault=r'Unmapped\s*\w+\s*(?:0x[0-9a-f]+\s*)?@[^\n]*|Unreachable code[^\n]*|Shader.*[Ee]rror[^\n]*'
    observed_faults=[]
    deadline = time.monotonic() + args.timeout
    try:
        while time.monotonic() < deadline and proc.poll() is None:
            if logpath.exists(): log = logpath.read_text(errors='replace')
            if emulogpath.exists():
                observed_faults=re.findall(hardfault,emulogpath.read_text(errors='replace'),re.I)[:12]
                if observed_faults:break
            if re.search(r'\] exit\s*$', log, re.M): break
            time.sleep(.5)
        time.sleep(1)
    finally:
        if proc.poll() is None: proc.terminate()
        proc.wait(timeout=15)
    log = logpath.read_text(errors='replace') if logpath.exists() else ''
    emulogpath = emu / 'user/log/azahar_log.txt'
    emulog = emulogpath.read_text(errors='replace') if emulogpath.exists() else ''
    faults = observed_faults or re.findall(hardfault,emulog,re.I)
    monitors = re.findall(r'monitor: [^\n]*',log)
    ioerrors = re.findall(r'world: failed to load[^\n]*|cell: texture failed:[^\n]*|save: .*FAILED[^\n]*|zfile: .*inflate failed[^\n]*|save: cannot read selected save[^\n]*',log)
    result = dict(case=args.case,ciaSha256=hashlib.sha256(args.cia.read_bytes()).hexdigest(),app=args.app,passed='\n' in log and bool(re.search(r'\] exit\s*$',log,re.M))
                  and log.count('expect: PASS') >= script.count('EXPECT:') and 'expect: FAIL' not in log
                  and 'save.json written' in log and not faults
                  and not monitors and not ioerrors
                  and (protected/'save.json').read_text()=='OTHER APP MUST STAY UNCHANGED\n',
                  expectPass=log.count('expect: PASS'), expectFail=log.count('expect: FAIL'),
                  saved='save.json written' in log, exitReached=bool(re.search(r'\] exit\s*$',log,re.M)),
                  emulatorFaults=faults[:12],monitors=monitors,ioerrors=ioerrors,
                  backgroundLoadMs=[int(x) for x in re.findall(r'world: streamed .*? in (\d+) ms',log)],
                  memoryQueries=len(re.findall(r'world: exterior memory query',log)),
                  referenceCellEvictions=len(re.findall(r'objects out of memory',log)),
                  allocationFailures=len(re.findall(r'background load ran out of memory|cannot allocate|inflate failed \(-4\)',log)),
                  dspInitialized='audio: ndspInit failed' not in log,
                  captures=len(list(app.glob('shot*.bmp'))), run=str(run))
    (run/'result.json').write_text(json.dumps(result,indent=2)+'\n'); print(json.dumps(result))
    return 0 if result['passed'] else 1

if __name__=='__main__': raise SystemExit(main())
