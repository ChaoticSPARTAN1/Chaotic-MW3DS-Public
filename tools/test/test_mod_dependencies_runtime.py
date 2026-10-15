"""Direct ESP selections cannot leave an enabled dependent without its master."""

import json
import os
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"
LOG = ROOT / "build/native/sd/3ds/mw3ds/log.txt"


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-mod-deps-") as temp:
        data = Path(temp)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "mods": [
                {"id": "master", "name": "Master.esp", "masters": []},
                {"id": "dependent", "name": "Dependent.esp", "masters": ["master"]},
            ],
        }), encoding="utf-8")
        for disabled, valid in (((), True), (("dependent",), True),
                                (("master",), False), (("master", "dependent"), True)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=30)
            assert (result.returncode == 0) == valid, (disabled, result.returncode, result.stdout)
            if not valid:
                assert "Dependent.esp requires Master.esp." in LOG.read_text(), disabled
        print("ESP dependency runtime: 4/4 combinations PASS")


if __name__ == "__main__":
    main()
