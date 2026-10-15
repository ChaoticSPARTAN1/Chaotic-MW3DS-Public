"""Round-trip missing ESP scripts and cell entries through a native save.

Requires the local out/data conversion and tools/test/native/build.py output.
"""

import json
import os
import subprocess
import tempfile
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"
DATA = ROOT / "out/data"


def read_json(path):
    raw = path.read_bytes()
    return json.loads(zlib.decompress(raw[8:]) if raw[:4] == b"MWZ1" else raw)


def main():
    start = read_json(DATA / "game.json")["cell"]
    with tempfile.TemporaryDirectory(prefix="mw3ds-dormant-save-") as temp:
        sd = Path(temp)
        app = sd / "3ds/mw3ds"
        app.mkdir(parents=True)
        (app / "start.txt").write_text(start + "\n", encoding="ascii")
        env = os.environ.copy()
        env.update(NATIVE_SD=str(sd), MW3DS_DATA=str(DATA), NATIVE_DRAW="0")

        def run(steps):
            (app / "autoinput.txt").write_text(steps, encoding="ascii")
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=90)
            assert result.returncode == 0, result.stdout + result.stderr
            log = (app / "log.txt").read_text(errors="replace")
            assert "autoinput: end" in log and "load FAILED" not in log, log[-3000:]

        run("1 0 0 0 0 SAVE:seed\n1 0 0 0 0\n")
        seed = read_json(app / "test_seed.sav")
        cell = seed["cell"]
        global_script = {"name": "mod_global_script", "ref": -1, "item": "",
                         "running": 0, "locals": [47]}
        ref_script = {"name": "mod_ref_script", "ref": 99999, "ref_c": cell,
                      "ref_id": "mod_thing", "item": "", "running": 0, "locals": [8]}
        ref_state = {"c": cell, "i": 99999, "id": "mod_thing", "count": 7}
        other_state = {"c": "mod_cell", "i": 0, "id": "mod_cell_thing", "count": 3}
        current_cell = read_json(next((DATA / "cells").rglob(start + ".json")))
        movable = next((i, ref) for i, ref in enumerate(current_cell["refs"])
                       if "actor" not in ref and ref.get("id"))
        moved_state = {"c": cell, "i": movable[0], "id": movable[1]["id"].lower(),
                       "at": "mod_cell", "opos": [2000, 3000, 4000], "orot": [0, 0, 0]}
        missing_item = {"id": "mod_missing_item", "count": 2, "equipped": False,
                        "condition": 34, "soul": "mod_soul", "charge": 17}
        missing_journal = {"quest": "mod_missing_quest", "index": 30,
                           "text": "A note from the disabled ESP."}
        missing_note = {"x": 120.5, "y": -42.25, "text": "Mod quest clue",
                        "quest": "mod_missing_quest"}
        used = {entry["name"].lower() for entry in seed["scripts"]}
        scripts = {}
        for section in DATA.glob("game_scripts*.json"):
            scripts.update(read_json(section)["scripts"])
        known_id, known_entry = next((key, entry) for key, entry in scripts.items()
                                     if key.lower() not in used and entry.get("locals"))
        extra_locals = list(range(1, len(known_entry["locals"]) + 4))
        known_script = {"name": known_id, "ref": -1, "item": "", "running": 0,
                        "locals": extra_locals}
        seed["scripts"].extend((global_script, ref_script, known_script))
        seed["refs"].extend((ref_state, other_state, moved_state))
        seed["inventory"].append(missing_item)
        seed["journal"].append(missing_journal)
        seed["journal_index"]["mod_missing_quest"] = 30
        seed["quests_finished"].append("mod_finished_quest")
        seed["map_notes"].append(missing_note)
        seed["tracked_quest"] = "mod_missing_quest"
        seed["tracked_lead_quest"] = "mod_missing_quest"
        seed["tracked_lead_id"] = "mod_missing_lead"
        seed["tracked_lead_cell"] = "mod_missing_cell"
        seed["tracked_lead_stage"] = 30
        seed["tracked_lead_index"] = 2
        (app / "test_injected.sav").write_text(json.dumps(seed, separators=(",", ":")), encoding="utf-8")
        for source, target in (("injected", "roundtrip"), ("roundtrip", "again")):
            run(f"1 0 0 0 0 LOAD:{source}\n1 0 0 0 0 SAVE:{target}\n1 0 0 0 0\n")
            saved = read_json(app / f"test_{target}.sav")
            assert global_script in saved["scripts"]
            assert ref_script in saved["scripts"]
            assert ref_state in saved["refs"]
            assert other_state in saved["refs"]
            assert moved_state in saved["refs"]
            assert missing_item in saved["inventory"]
            assert missing_journal in saved["journal"]
            assert saved["journal_index"]["mod_missing_quest"] == 30
            assert "mod_finished_quest" in saved["quests_finished"]
            assert missing_note in saved["map_notes"]
            assert saved["tracked_quest"] == "mod_missing_quest"
            assert saved["tracked_lead_quest"] == "mod_missing_quest"
            assert saved["tracked_lead_id"] == "mod_missing_lead"
            assert saved["tracked_lead_cell"] == "mod_missing_cell"
            assert saved["tracked_lead_stage"] == 30
            assert saved["tracked_lead_index"] == 2
            assert any(entry.get("name", "").lower() == known_id.lower()
                       and entry.get("locals") == extra_locals for entry in saved["scripts"])
        print("Dormant save state: scripts, cells, moved references, inventory, quests, map notes, and extra locals preserved twice")


if __name__ == "__main__":
    main()
