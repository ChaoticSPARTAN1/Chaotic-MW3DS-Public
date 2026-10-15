"""Earlier ESP scripts retain separately movable/hideable render and collision."""

import os
import json
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from convert_cell import moving_objects, toggled_objects  # noqa: E402
from mwfiles import Record  # noqa: E402


def object_record(name, script="", tag="STAT"):
    return Record(tag, 0, [("NAME", name.encode() + b"\0"),
                           ("SCRI", script.encode() + b"\0")])


class ScriptGeometryTests(unittest.TestCase):
    def test_prior_script_and_object_attachment_preserve_self_commands(self):
        old = object_record("gate", "old_gate")
        latest = object_record("gate")
        db = {"SCPT": {"old_gate": "begin old_gate\nend"}, "dialogue": [],
              "script_variants": {"old_gate": [("", "begin old_gate\nMove Z 12\nDisable\nend"),
                                                ("a", "begin old_gate\nend")]},
              "objects": {"gate": latest}, "object_variants": {"gate": [("", old), ("a", latest)]}}
        self.assertEqual(moving_objects(db), {"gate"})
        self.assertEqual(toggled_objects(db), {"gate"})

    def test_named_targets_in_prior_info_and_script_versions(self):
        db = {"SCPT": {"quest": "begin quest\nend"}, "dialogue": [],
              "script_variants": {"quest": [("", '"wall"->SetScale 2\n"wall"->Disable'),
                                             ("a", "begin quest\nend")]},
              "dialogue_variants": {("test", 0, "id"): [("", Record("INFO", 0, [
                  ("BNAM", b'"bridge"->PositionCell 1 2 3 0 "Test"\n"bridge"->Enable\0')])),
                  ("a", Record("INFO", 0, []))]},
              "objects": {"wall": object_record("wall"), "bridge": object_record("bridge"),
                          "actor": object_record("actor", tag="NPC_")}}
        self.assertEqual(moving_objects(db), {"wall", "bridge"})
        self.assertEqual(toggled_objects(db), {"wall", "bridge"})

    def test_current_dialogue_moves_and_actor_context_stays_separate(self):
        dialogue = Record("INFO", 0, [("BNAM", b'Position 1 2 3 0\n"lift"->SetPos Z 4\0')])
        db = {"SCPT": {}, "dialogue": [{"infos": [dialogue]}],
              "objects": {"lift": object_record("lift"), "other": object_record("other"),
                          "actor": object_record("actor", tag="CREA")}}
        self.assertEqual(moving_objects(db), {"lift"})
        self.assertEqual(toggled_objects(db), set())

    def test_decorative_exception_and_comments_remain_consistent(self):
        db = {"SCPT": {"float": 'Move Z 1\n; "other"->Rotate Z 1'}, "dialogue": [],
              "objects": {"decoration": object_record("decoration", "float"),
                          "other": object_record("other")}}
        self.assertEqual(moving_objects(db), set())


def real_check():
    from convert_cell import Converter
    import convert_cell
    from level import read_ini, weather
    from mwfiles import Archives, load_db
    from terrain import CELL_SIZE, Terrain
    import textures
    import numpy as np

    db = load_db()
    key = "ex_hlaalu_wall_01"
    latest = "begin previous_mover\nend"
    db["SCPT"]["previous_mover"] = latest
    db["script_variants"]["previous_mover"] = [
        ("", f'begin previous_mover\n"{key}"->SetPos Z 500\nend'), ("a", latest)]
    assert key in moving_objects(db)
    archive = Archives()
    with tempfile.TemporaryDirectory(prefix="mw3ds-script-geometry-") as temp:
        out = Path(temp).resolve() / "data"
        with patch.object(convert_cell, "OUT", out), patch.object(textures, "OUT", out), \
                patch.object(textures, "CACHE", out.parent / "texture_cache.json"):
            converter = Converter(db, archive, textures.TextureSet(archive, 128))
            land = Terrain(db, -4, -4, -2, -2)
            walk = (-4 * CELL_SIZE, -4 * CELL_SIZE, -1 * CELL_SIZE, -1 * CELL_SIZE)
            result = converter.exterior_cell(-3, -3, land, walk, weather(read_ini(), "Clear"),
                                             True, "Balmora", "script_geometry")
            walls = [ref for ref in result["refs"] if ref["id"].lower() == key]
            assert len(walls) == 14 and all("door_mesh" in ref and "col" not in ref for ref in walls)
            assert any("mod" not in ref for ref in walls)
            db["script_variants"]["previous_mover"][0] = (
                "", f'begin previous_mover\n"{key}"->Disable\nend')
            converter = Converter(db, archive, textures.TextureSet(archive, 128))
            result = converter.exterior_cell(-3, -3, land, walk, weather(read_ini(), "Clear"),
                                             True, "Balmora", "script_toggle")
            walls = [ref for ref in result["refs"] if ref["id"].lower() == key]
            assert len(walls) == 14 and all(ref.get("ranges") and ref.get("col") for ref in walls)
            collection = textures.TextureSet(archive, 32)
            converter = Converter(db, archive, collection)
            reference = {"id": key, "pos": [0, 0, 0], "rot": [0, 0, 0], "scale": 1}
            env = {"file": "test_toggle", "interior": True, "chunk": convert_cell.INTERIOR_CHUNK,
                   "ambient": np.ones(3), "sun": np.zeros(3), "sun_dir": convert_cell.INTERIOR_SUN_DIR,
                   "info": {"interior": True, "ambient": [255, 255, 255, 255], "fog": [0, 0, 0, 255],
                            "fog_density": 0, "fog_start": 0, "fog_end": 0, "water_z": 0,
                            "water": False, "bounds": [0, 0, 0, 0]}}
            single = converter.convert("Test", [reference], env, None)
            (out / "cells/test_toggle.json").write_text(json.dumps({"refs": single["refs"]}), encoding="utf-8")
            stats = collection.encode()
            assert not stats["failed"], stats
            environment = os.environ.copy()
            environment["MW3DS_SCRIPT_TOGGLE_FIXTURE"] = out.as_posix()
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run([root / "build/native/mw3ds-native.exe"], cwd=root,
                                    env=environment, capture_output=True, text=True, timeout=30)
            assert result.returncode == 0 and "TOGGLERANGES" in result.stdout, (
                f"native exit {result.returncode}\n" + result.stdout + result.stderr)
            print(next(line for line in result.stdout.splitlines() if line.startswith("TOGGLERANGES")))
        print("real Balmora: all 14 earlier-script movement targets have separate runtime meshes PASS")
        print("real Balmora: all 14 earlier-script toggle targets retain visible and collision ranges PASS")


if __name__ == "__main__":
    result = unittest.TextTestRunner().run(unittest.defaultTestLoader.loadTestsFromTestCase(ScriptGeometryTests))
    if not result.wasSuccessful():
        sys.exit(1)
    if os.environ.get("MW3DS_SCRIPT_GEOMETRY_REAL_STAGE"):
        real_check()
