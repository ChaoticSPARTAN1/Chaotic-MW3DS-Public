"""Near-field model choices keep cell geometry and reference metadata together."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from mwfiles import Record
from object_geometry import build_object_geometry, model_chains

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def record(model):
    return Record("STAT", 0, [("NAME", b"tower\0"), ("MODL", model.encode() + b"\0")])


def reference(col=0):
    return {"id": "tower", "type": "STAT", "pos": [0, 0, 0], "rot": [0, 0, 0],
            "scale": 1, "bbox": [[0, 0, 0], [col * 10, 10, 10]],
            "col": [col, col], "ranges": [[0, col, 3]]}


def run(directory, disabled):
    env = os.environ.copy()
    env["MW3DS_OBJECT_GEOMETRY_FIXTURE"] = str(directory)
    env["MW3DS_DISABLED_ESP_IDS"] = disabled
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    return [line.split("\t") for line in result.stdout.splitlines() if line.startswith("OBJECTCELL\t")]


def main():
    base, newer = record("old.nif"), record("new.nif")
    db = {"object_variants": {"tower": [("", base), ("a", newer)]}}
    chains = model_chains(db, [reference()])
    assert len(chains) == 1
    additive = model_chains({"object_variants": {"tower": [("a", newer)]}}, [reference()])
    assert len(additive) == 1
    absent = []
    build_object_geometry(additive, {"test": {"refs": [reference()], "npcs": []}},
                          lambda _base, overrides, _file: (
                              absent.append(overrides["tower"]),
                              {"refs": [reference()], "npcs": []})[1])
    assert absent == [None], absent
    calls = []
    def convert(base_file, overrides, filename):
        calls.append((base_file, overrides["tower"].zstr("MODL"), filename))
        return {"refs": [reference(5)], "npcs": []}
    geometry = build_object_geometry(chains, {
        "test": {"refs": [reference(1)], "npcs": []},
        "test_land": {"refs": [reference(2)], "npcs": []}}, convert)
    assert len(geometry["profiles"]) == 4 and len(calls) == 2, (geometry, calls)
    assert {call[1] for call in calls} == {"old.nif"}
    try:
        build_object_geometry(chains, {"test": {"refs": [reference()], "npcs": []}},
                              lambda _base, _overrides, _file: {"refs": [dict(reference(), id="other")],
                                                                 "npcs": []})
        raise AssertionError("Changed reference identity was accepted")
    except ValueError as error:
        assert "reference identity" in str(error)

    with tempfile.TemporaryDirectory(prefix="mw3ds-object-geometry-") as temp:
        out = Path(temp)
        (out / "cells").mkdir()
        (out / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False,
            "cells": [{"name": "Test", "file": "test", "interior": False, "grid": [0, 0]}],
        }), encoding="utf-8")
        (out / "game_land_variants.json").write_text(json.dumps({"land_variants": [
            {"id": "0,0", "sources": ["", "land"]}]}), encoding="utf-8")
        (out / "game_land_geometry.json").write_text(json.dumps({"land_geometry": [
            {"id": "0,0", "neighbors": ["0,0"], "textures": [], "profiles": [
                {"versions": [1], "file": "test_land"}, {"versions": [0], "file": "test"}]}]}),
            encoding="utf-8")
        (out / "game_object_geometry.json").write_text(json.dumps({"object_geometry": [
            {"id": "test", "objects": geometry["objects"], "profiles": geometry["profiles"]}]}),
            encoding="utf-8")
        names = {("test_land", 1): 2, ("test_land", 0): 5,
                 ("test", 1): 1, ("test", 0): 5}
        for profile in geometry["profiles"]:
            file = profile["file"]
            base_file = profile["base"]
            col = names[(base_file, profile["versions"][0])]
            (out / "cells" / (file + ".json")).write_text(json.dumps({
                "refs": [reference(col)]}), encoding="utf-8")
        expected = {"": "test_land", "a": "test_land_obj_p1", "land": "test",
                    "a,land": "test_obj_p1"}
        for disabled, chosen in expected.items():
            lines = run(out, disabled)
            off = set(filter(None, disabled.split(",")))
            assert len(lines) == 3 and [line[1] for line in lines] == ["0", "1", "2"], lines
            assert [line[3] for line in lines] == ["test_land", chosen, "test_land"], lines
            assert all(line[2] == "test" and line[4] == "1" for line in lines), lines
            assert int(lines[1][5]) == names[("test" if "land" in off else "test_land",
                                              0 if "a" in off else 1)], lines
        # Older LAND packs omitted the alternate reference JSON. Their base
        # JSON remains valid because LAND conversion kept the same ranges.
        (out / "cells/test_land.json").unlink()
        legacy = run(out, "")
        assert legacy[0][3] == "test_land" and legacy[0][5] == "1", legacy
        root = out / 'game.json'
        original = json.loads(root.read_text(encoding='utf-8'))
        env = os.environ.copy()
        env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(out), MW3DS_DISABLED_ESP_IDS='')
        for version in (1, 2, True, '1'):
            root.write_text(json.dumps(dict(original, geometry_reference_version=version)), encoding='utf-8')
            missing = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            assert missing.returncode == 2, (version, missing.stdout + missing.stderr)
        (out / 'cells/test_land.json').write_text(json.dumps({'refs': [reference(2)]}), encoding='utf-8')
        root.write_text(json.dumps(dict(original, geometry_reference_version=1)), encoding='utf-8')
        for disabled in expected: run(out, disabled)
        # An exterior header fallback must keep the already selected terrain.
        (out / 'game_cell_header_variants.json').write_text(json.dumps({'cell_header_variants': [
            {'id': 'test', 'versions': [{'source': '', 'file': 'test'}, {'source': 'a', 'file': 'test'}]}]}), encoding='utf-8')
        lines = run(out, 'a')
        assert lines[1][3] == 'test_land_obj_p1', lines
        root.write_text(json.dumps(original), encoding='utf-8')
        # Model geometry does change those ranges, so its JSON is required.
        (out / "cells/test_land_obj_p1.json").unlink()
        env = os.environ.copy()
        env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(out), MW3DS_DISABLED_ESP_IDS="a")
        missing = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert missing.returncode == 2, missing.stdout + missing.stderr
    with tempfile.TemporaryDirectory(prefix="mw3ds-additive-object-") as temp:
        out = Path(temp)
        (out / "cells").mkdir()
        obj = {"id": "tower", "type": "STAT", "name": "Tower", "script": ""}
        (out / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False,
            "cells": [{"name": "Test", "file": "test", "interior": False, "grid": [0, 0]}],
            "objects": {"tower": obj}}), encoding="utf-8")
        (out / "game_object_variants.json").write_text(json.dumps({"object_variants": [
            {"id": "tower", "versions": [{"source": "a", "object": obj}]}]}), encoding="utf-8")
        (out / "game_object_geometry.json").write_text(json.dumps({"object_geometry": [
            {"id": "test", "objects": [{"id": "tower", "sources": ["a"]}], "profiles": [
                {"base": "test", "versions": [0], "file": "test"},
                {"base": "test", "versions": [-1], "file": "test_obj_p1"}]}]}), encoding="utf-8")
        (out / "cells/test.json").write_text(json.dumps({"refs": [reference(3)]}), encoding="utf-8")
        (out / "cells/test_obj_p1.json").write_text(json.dumps({
            "refs": [dict(reference(0), object_absent=True)]}), encoding="utf-8")
        lines = run(out, "a")
        assert [line[3] for line in lines] == ["test", "test_obj_p1", "test"], lines
        assert [line[8] for line in lines] == ["0", "1", "0"], lines
    if os.getenv("MW3DS_OBJECT_REAL_STAGE"):
        real_check()
    print("object model and LAND geometry selection, reference metadata, reload PASS")


def real_check():
    """Use two installed NIFs in one real cell; private game files stay outside Git."""
    from convert_cell import Converter
    from level import read_ini, weather
    from mwfiles import Archives, load_db
    from terrain import CELL_SIZE, Terrain
    from textures import OUT, TextureSet

    db = load_db()
    key = "ex_hlaalu_wall_01"
    old = db["objects"][key]
    replaced = [(tag, b"x\\Ex_hlaalu_buttress_03.NIF\0" if tag == "MODL" else data)
                for tag, data in old.subs]
    new = Record(old.tag, old.flags, replaced)
    db["objects"][key] = new
    db["object_variants"][key] = [("", old), ("synthetic_model", new)]
    arch = Archives()
    textures = TextureSet(arch, 128, False)
    converter = Converter(db, arch, textures)
    gx, gy = -3, -3
    terrain = Terrain(db, gx - 1, gy - 1, gx + 1, gy + 1)
    lighting = weather(read_ini(), "Clear")
    walk = ((gx - 1) * CELL_SIZE, (gy - 1) * CELL_SIZE,
            (gx + 2) * CELL_SIZE, (gy + 2) * CELL_SIZE)
    base = converter.exterior_cell(gx, gy, terrain, walk, lighting, True, "Balmora",
                                   "object_fixture")
    chains = model_chains(db, base["refs"])
    assert [name for name, _ in chains] == [key], chains
    made = {}
    def convert(_base, overrides, filename):
        result = converter.exterior_cell(gx, gy, terrain, walk, lighting, True, "Balmora",
                                         filename, object_overrides=overrides)
        made[filename] = result
        return result
    geometry = build_object_geometry(chains, {base["file"]: base}, convert)
    older_file = next(row["file"] for row in geometry["profiles"] if row["versions"] == (0,))
    current = [ref for ref in base["refs"] if ref["id"].lower() == key]
    earlier = [ref for ref in made[older_file]["refs"] if ref["id"].lower() == key]
    assert len(current) == len(earlier) == 14
    assert any(a.get("bbox") != b.get("bbox") or a.get("col") != b.get("col")
               for a, b in zip(current, earlier))
    assert (OUT / "cells" / "object_fixture.cel").read_bytes() != (
        OUT / "cells" / (older_file + ".cel")).read_bytes()
    db["object_variants"][key] = [("synthetic_model", new)]
    additive_chains = model_chains(db, base["refs"])
    assert [name for name, _ in additive_chains] == [key]
    absent_files = {}
    def convert_absent(_base, overrides, filename):
        result = converter.exterior_cell(gx, gy, terrain, walk, lighting, True, "Balmora",
                                         filename, object_overrides=overrides)
        absent_files[filename] = result
        return result
    additive_profiles = build_object_geometry(additive_chains, {base["file"]: base}, convert_absent)
    absent_file = next(row["file"] for row in additive_profiles["profiles"]
                       if row["versions"] == (-1,))
    vanished = [ref for ref in absent_files[absent_file]["refs"] if ref["id"].lower() == key]
    assert len(vanished) == 14 and all(ref.get("object_absent") for ref in vanished)
    assert all("col" not in ref and "ranges" not in ref for ref in vanished)
    print(f"real Balmora cell: {len(current)} overridden walls have distinct NIF geometry and collision PASS")


if __name__ == "__main__":
    main()
