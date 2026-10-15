"""Check CELL header fallback, geometry choice, and additive-cell absence."""

import json
import os
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-cell-header-") as temp:
        data = Path(temp)
        (data / "game.json").write_text(json.dumps({
            "cell": "Core", "chargen": False,
            "cells": [
                {"name": "Core", "file": "core", "interior": True},
                {"name": "Added", "file": "added", "interior": True},
                {"name": "Outside", "file": "ext_m7_m9", "interior": False,
                 "grid": [-7, -9], "region": "firemoth region"},
            ],
        }), encoding="utf-8")
        (data / "game_cell_header_variants_0.json").write_text(json.dumps({
            "cell_header_variants": [
                {"id": "core", "versions": [
                    {"source": "", "file": "core_head_v0", "nosleep": True, "region": ""},
                    {"source": "a", "file": "core", "nosleep": False, "region": ""},
                ]},
                {"id": "added", "versions": [
                    {"source": "b", "file": "added", "nosleep": False, "region": ""},
                ]},
                {"id": "ext_m7_m9", "versions": [
                    {"source": "", "file": "ext_m7_m9", "nosleep": False,
                     "region": "bitter coast region"},
                    {"source": "b", "file": "ext_m7_m9", "nosleep": False,
                     "region": "firemoth region"},
                ]},
            ],
        }), encoding="utf-8")
        expected = {
            (): [("core", "1", "0", "", ""), ("added", "1", "0", "", ""),
                 ("ext_m7_m9", "1", "0", "firemoth region", "")],
            ("a",): [("core", "1", "1", "", "core_head_v0"),
                     ("added", "1", "0", "", ""),
                     ("ext_m7_m9", "1", "0", "firemoth region", "")],
            ("b",): [("core", "1", "0", "", ""), ("added", "0", "0", "", ""),
                     ("ext_m7_m9", "1", "0", "bitter coast region", "ext_m7_m9")],
            ("a", "b"): [("core", "1", "1", "", "core_head_v0"),
                         ("added", "0", "0", "", ""),
                         ("ext_m7_m9", "1", "0", "bitter coast region", "ext_m7_m9")],
        }
        for disabled, want in expected.items():
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            got = [tuple(line.split("\t")[1:]) for line in result.stdout.splitlines()
                   if line.startswith("CELLHEAD\t")]
            assert got == want, (disabled, got, want)
        print("CELL header runtime: 4/4 combinations PASS")


if __name__ == "__main__":
    main()
