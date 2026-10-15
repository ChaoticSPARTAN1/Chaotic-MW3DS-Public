"""Choose ENCH records after ESP switches without rebuilding the pack."""

import json
import os
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def entry(cost, effect):
    return {"type": 2, "cost": cost, "charge": 100,
            "effects": [{"effect": effect, "skill": -1, "attribute": -1,
                         "min": 1, "max": 1, "duration": 1, "range": 0}]}


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-enchant-") as temp:
        data = Path(temp)
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "cells": [],
            "enchantments": {"test_enchant": entry(30, 76), "added_enchant": entry(9, 77)},
        }), encoding="utf-8")
        (data / "game_enchantment_variants_0.json").write_text(json.dumps({
            "enchantment_variants": [
                {"id": "test_enchant", "versions": [
                    {"source": "", "entry": entry(10, 74)},
                    {"source": "a", "entry": entry(20, 75)},
                    {"source": "b", "entry": entry(30, 76)},
                ]},
                {"id": "added_enchant", "versions": [
                    {"source": "b", "entry": entry(9, 77)},
                ]},
            ],
        }), encoding="utf-8")
        for disabled, cost, additive in (((), 30, True), (("a",), 30, True),
                                         (("b",), 20, False), (("a", "b"), 10, False)):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 0, result.stderr + result.stdout
            rows = {parts[1]: parts[2:] for line in result.stdout.splitlines()
                    if (parts := line.split("\t"))[0] == "ENCHANT"}
            assert rows["test_enchant"] == ["12", str(cost), "100", "1"], (disabled, rows)
            assert ("added_enchant" in rows) == additive, (disabled, rows)
        print("ENCH runtime: 4/4 combinations PASS")


if __name__ == "__main__":
    main()
