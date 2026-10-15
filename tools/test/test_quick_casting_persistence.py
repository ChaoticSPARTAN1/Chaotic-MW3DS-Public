"""Restart the real runtime after Options saves each Quick casting value."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/native/mw3ds-native.exe")
    parser.add_argument("--data", type=Path, default=ROOT / "out/data")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="mw3ds-casting-restart-") as temp:
        sd = Path(temp)
        app = sd / "3ds/mw3ds"
        app.mkdir(parents=True)
        (app / "start.txt").write_text("Balmora\n", encoding="ascii")
        (app / "settings.txt").write_text("controls.quick_casting=1\n", encoding="ascii")
        env = os.environ.copy()
        env.update(NATIVE_SD=str(sd), MW3DS_DATA=str(args.data.resolve()), NATIVE_DRAW="0")
        env.pop("MW3DS_FAILFAST", None)
        for expected in [1, 0, 1, 0]:
            case = "player-magic-casting-persistence" + ("-on" if expected else "")
            (app / "autoinput.txt").write_bytes((ROOT / "tools/test/cases" / (case + ".txt")).read_bytes())
            result = subprocess.run([args.exe.resolve()], cwd=ROOT, env=env,
                                    capture_output=True, text=True, timeout=120)
            log = (app / "log.txt").read_text(encoding="utf-8", errors="replace")
            assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
            assert log.count("expect: PASS") == 2 and "expect: FAIL" not in log, log[-6000:]
            assert "autoinput: end" in log and "drive: FAIL" not in log, log[-6000:]
            assert f"controls.quick_casting={1 - expected}\n" in (app / "settings.txt").read_text()
        print("Quick casting restart: 8/8 runtime checks PASS (On/Off/On/Off; Options saves each next value)")


if __name__ == "__main__":
    main()
