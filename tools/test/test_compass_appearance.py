"""Exercise compass touch controls, restart persistence, defaults and invalid settings in the real runtime."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
DEFAULTS = dict(bottom=0, scale=100, bar_alpha=30, marker_alpha=100, city_names=1,
                location_label=1, discovery=1, quest_hue=0, quest_saturation=0,
                quest_brightness=100, icon_hue=0, icon_saturation=0, icon_brightness=100)
CUSTOM = dict(bottom=1, scale=200, bar_alpha=50, marker_alpha=25, city_names=0,
              location_label=0, discovery=0, quest_hue=120, quest_saturation=100,
              quest_brightness=50, icon_hue=360, icon_saturation=50, icon_brightness=75)


def expectations(values):
    return [f"0.3 0 0 0 0 EXPECT:compass.{key}:eq:{value}" for key, value in values.items()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/native/mw3ds-native.exe")
    parser.add_argument("--data", type=Path, default=ROOT / "out/data")
    parser.add_argument("--output", type=Path, default=ROOT / "build/compass-appearance-restart")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    results = {}
    with tempfile.TemporaryDirectory(prefix="mw3ds-compass-") as temp:
        sd = Path(temp)
        app = sd / "3ds/mw3ds"
        app.mkdir(parents=True)
        (app / "start.txt").write_text("Balmora\n", encoding="ascii")
        env = os.environ.copy()
        env.update(NATIVE_SD=str(sd), MW3DS_DATA=str(args.data.resolve()), NATIVE_DRAW="0")
        env.pop("MW3DS_FAILFAST", None)

        def run(name, steps):
            (app / "autoinput.txt").write_text("\n".join(steps) + "\n", encoding="ascii")
            result = subprocess.run([args.exe.resolve()], cwd=ROOT, env=env,
                                    capture_output=True, text=True, timeout=120)
            log = (app / "log.txt").read_text(encoding="utf-8", errors="replace")
            (output / f"{name}.log").write_text(log, encoding="utf-8")
            errors = [line for line in log.splitlines() if any(token in line for token in
                      ("expect: FAIL", "drive: FAIL", "monitor: ", "inflate failed", "serialization failed"))]
            count = sum(" EXPECT:" in line for line in steps)
            assert result.returncode == 0 and not errors and "autoinput: end" in log, (name, result, errors, log[-3000:])
            assert log.count("expect: PASS") == count, (name, count, log[-3000:])
            results[name] = count
            if (app / "settings.txt").exists():
                (output / f"{name}-settings.txt").write_bytes((app / "settings.txt").read_bytes())

        steps = (ROOT / "tools/test/cases/goty-compass-appearance.txt").read_text().splitlines()
        run("touch-controller", steps)
        saved = (app / "settings.txt").read_text()
        for key, value in CUSTOM.items():
            assert f"compass.{key}={value}\n" in saved, (key, saved)
        run("restart", ["3 0 0 0 0 MSG", *expectations(CUSTOM),
                        "0.3 0 0 0 0 EXPECT:questcompasshudy:ge:179",
                        "0.3 0 0 0 0 EXPECT:questcompasshudy:lt:180",
                        "0.3 0 0 0 0 EXPECT:questcompasshudwidth:eq:380"])
        run("defaults", ["3 0 0 0 0 MSG", "0.3 0 0 0 0 SCREEN:map",
                         "0.3 0 0 0 0 TAP:130:222", "0.3 0 0 0 0 TAP:160:183",
                         "0.3 0 0 0 0 TAP:284:169", "0.3 0 0 0 0 UP",
                         "0.3 0 0 0 0", "0.3 0 0 0 0 UP", "0.3 0 0 0 0 A",
                         "0.3 0 0 0 0 EXPECT:compassguide:eq:1", "0.3 0 0 0 0 B",
                         "0.3 0 0 0 0 TAP:58:222", *expectations(DEFAULTS)])
        run("defaults-restart", ["3 0 0 0 0 MSG", *expectations(DEFAULTS),
                                 "0.3 0 0 0 0 EXPECT:questcompasshudy:eq:8"])
        (app / "settings.txt").write_text(
            "compass.bottom=-4\ncompass.scale=999999999999999999999999\n"
            "compass.bar_alpha=-20\ncompass.marker_alpha=180\ncompass.city_names=9\n"
            "compass.location_label=0garbage\ncompass.discovery=\n"
            "compass.quest_hue=100\ncompass.quest_hue=nan\ncompass.quest_saturation=101\n"
            "compass.quest_brightness=-1\ncompass.icon_hue=-30\n"
            "compass.icon_saturation=25 \t\ncompass.icon_brightness=999999\n"
            "compass.unknown=1\nmap.quest_compass=0\n", encoding="ascii")
        invalid = dict(bottom=0, scale=200, bar_alpha=0, marker_alpha=100, city_names=1,
                       location_label=1, discovery=1, quest_hue=100, quest_saturation=100,
                       quest_brightness=0, icon_hue=0, icon_saturation=25, icon_brightness=100)
        run("invalid-settings", ["3 0 0 0 0 MSG", *expectations(invalid),
                                 "0.3 0 0 0 0 EXPECT:questcompass:eq:0"])
    (output / "result.json").write_text(json.dumps({"checks": results, "pass": True}, indent=2) + "\n")
    print(f"Compass appearance: PASS ({sum(results.values())} runtime checks, five separate processes)")


if __name__ == "__main__":
    main()
