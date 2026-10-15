"""SSCR startup scripts follow their enabled ESP providers."""

import json
import os
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-startup-") as temp:
        data = Path(temp)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "startup_scripts": ["Core", "OnlyA", "Shared"],
            "startup_script_sources": [
                {"name": "Core", "sources": [""]},
                {"name": "OnlyA", "sources": ["a"]},
                {"name": "Shared", "sources": ["a", "b"]},
            ],
        }), encoding="utf-8")
        expected = {
            (): ["Core", "OnlyA", "Shared"],
            ("a",): ["Core", "Shared"],
            ("b",): ["Core", "OnlyA", "Shared"],
            ("a", "b"): ["Core"],
        }
        for disabled, want in expected.items():
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            got = [line.split("\t", 1)[1] for line in result.stdout.splitlines()
                   if line.startswith("STARTUP\t")]
            assert got == want, (disabled, got, want)
        print("SSCR runtime: 4/4 combinations PASS")


if __name__ == "__main__":
    main()
