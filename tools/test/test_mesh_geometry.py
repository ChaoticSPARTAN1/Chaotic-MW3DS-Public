"""Same-path placeable mesh sources select geometry, bounds and collision together."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from mwfiles import Archives, Record
from mesh_geometry import build_mesh_geometry, mesh_chains
from test_object_geometry import reference, run

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def record(key, model, tag="STAT"):
    return Record(tag, 0, [("NAME", key.encode() + b"\0"), ("MODL", model.encode() + b"\0")])


def layers(root, paths, payloads):
    for directory, files in zip(paths, payloads):
        for name, data in files.items():
            file = directory.joinpath(*name.replace("\\", "/").split("/"))
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(data)
    (root / "asset-layers.json").write_text(json.dumps([
        {"path": str(directory), "sources": sources}
        for directory, sources in zip(paths[1:], (["a"], ["b"], ["a", "b"]))]), encoding="utf-8")


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-mesh-sources-") as temp:
        root = Path(temp)
        paths = [root / name for name in ("Data Files", "a", "b", "shared")]
        for path in paths:
            path.mkdir()
        layers(root, paths, [
            {"meshes/tower.nif": b"base"},
            {"meshes/tower.nif": b"a", "meshes/added.nif": b"added"},
            {"meshes/tower.nif": b"b"},
            {"meshes/shared.nif": b"shared"}])
        archive = Archives(data_files=paths[0], overlays=paths[1:])
        db = {"objects": {"tower": record("tower", "tower.nif"),
                          "added": record("added", "added.nif"),
                          "shared": record("shared", "shared.nif"),
                          "actor": record("actor", "tower.nif", "CREA")}}
        refs = [{"id": key} for key in db["objects"]]
        chains = mesh_chains(db, archive, refs)
        assert len(chains) == 3, chains
        assert mesh_chains(db, archive, [{"id": "actor"}]) == []
        assert mesh_chains(db, archive, refs, {key: None for key in db["objects"]}) == []
        rows, expected = [], {}
        out = root / "pack"
        (out / "cells").mkdir(parents=True)
        baseline = {"refs": [reference(9)], "npcs": []}
        for base in ("test", "test_land", "test_obj", "test_land_obj"):
            def convert(choices, filename):
                selected = archive.with_versions(choices)
                tower = selected.read("meshes/tower.nif")
                col = {b"base": 1, b"a": 2, b"b": 3}[tower]
                col += 10 * selected.exists("meshes/added.nif")
                col += 100 * selected.exists("meshes/shared.nif")
                assert selected.exists("meshes/added.nif") == ("meshes\\added.nif" in selected.names())
                expected[filename] = col
                (out / "cells" / (filename + ".json")).write_text(json.dumps({"refs": [reference(col)]}))
                return {"refs": [reference(col)], "npcs": []}
            geometry = build_mesh_geometry(chains, base, baseline, convert)
            expected[base] = 113
            (out / "cells" / (base + ".json")).write_text(json.dumps({"refs": [reference(113)]}))
            rows.append({"id": "test", **geometry})
        (out / "game.json").write_text(json.dumps({"cell": "Test", "chargen": False,
            "cells": [{"name": "Test", "file": "test", "interior": False, "grid": [0, 0]}]}))
        (out / "game_mesh_geometry.json").write_text(json.dumps({"mesh_geometry": rows}))
        (out / "game_land_variants.json").write_text(json.dumps({"land_variants": [
            {"id": "0,0", "sources": ["", "land"]}]}))
        (out / "game_land_geometry.json").write_text(json.dumps({"land_geometry": [
            {"id": "0,0", "neighbors": ["0,0"], "textures": [], "profiles": [
                {"versions": [1], "file": "test_land"}, {"versions": [0], "file": "test"}]}]}))
        (out / "game_object_geometry.json").write_text(json.dumps({"object_geometry": [
            {"id": "test", "objects": [{"id": "tower", "sources": ["", "object"]}],
             "profiles": [{"base": base, "versions": [version], "file": file}
                          for base in ("test", "test_land")
                          for version, file in ((1, base + "_obj"), (0, base))]}]}))
        for mask in range(16):
            disabled = [name for bit, name in enumerate(("a", "b", "object", "land")) if mask & (1 << bit)]
            base = "test" + ("_land" if "land" not in disabled else "")
            base += "_obj" if "object" not in disabled else ""
            row = next(row for row in rows if row["base"] == base)
            chosen = tuple(next((i for i in range(len(chain) - 1, -1, -1)
                                 if chain[i].active(disabled)), -1) for _, chain in chains)
            filename = next(p["file"] for p in row["profiles"] if tuple(p["versions"]) == chosen)
            lines = run(out, ",".join(disabled))
            assert [line[3] for line in lines] == ["test_land_obj", filename, "test_land_obj"], lines
            assert int(lines[1][5]) == expected[filename], lines
        selected_row = rows[-1]
        alt = next(p["file"] for p in selected_row["profiles"] if p["file"] != selected_row["base"])
        (out / "cells" / (alt + ".json")).unlink()
        env = os.environ.copy()
        env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(out), MW3DS_DISABLED_ESP_IDS="a")
        result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 2, result.stdout + result.stderr
        (out / "cells" / (alt + ".json")).write_text(json.dumps({"refs": [reference(9)]}))
        selected_row["profiles"][0]["file"] = "../escape"
        (out / "game_mesh_geometry.json").write_text(json.dumps({"mesh_geometry": rows}))
        env["MW3DS_DISABLED_ESP_IDS"] = ""
        result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 2, result.stdout + result.stderr
        # Even if a builder callback makes a mesh, saved reference IDs/order must survive.
        try:
            build_mesh_geometry(chains, "test", baseline,
                                lambda *_: {"refs": [dict(reference(), id="other")], "npcs": []})
            raise AssertionError("Changed reference identity accepted")
        except ValueError as error:
            assert "reference identity" in str(error)
    print("mesh sources: 16 mesh/object/LAND combinations, additive/shared ownership, reload and malformed metadata PASS")
    if os.environ.get("MW3DS_MESH_REAL_STAGE"):
        real_check()


def real_check():
    import convert_cell
    import textures
    from convert_cell import Converter
    from level import read_ini, weather
    from mwfiles import load_db
    from terrain import CELL_SIZE, Terrain

    db, original = load_db(), Archives()
    key = "ex_hlaalu_wall_01"
    old = db["objects"][key]
    first = original.read("meshes\\" + old.zstr("MODL"))
    other = original.read("meshes\\x\\Ex_hlaalu_buttress_03.NIF")
    db["objects"][key] = Record(old.tag, old.flags,
        [(tag, b"x\\source_wall.nif\0" if tag == "MODL" else data) for tag, data in old.subs])
    with tempfile.TemporaryDirectory(prefix="mw3ds-real-mesh-source-") as temp:
        root = Path(temp)
        paths = [root / name for name in ("Data Files", "a", "b", "shared")]
        for path in paths:
            path.mkdir()
        layers(root, paths, [{"meshes/x/source_wall.nif": first},
                             {"meshes/x/source_wall.nif": other},
                             {"meshes/x/source_wall.nif": first}, {}])
        archive = Archives(data_files=paths[0], overlays=[directory for directory, _ in original.layers] + paths[1:])
        out = root / "pack"
        with patch.object(convert_cell, "OUT", out), patch.object(textures, "OUT", out):
            converter = Converter(db, archive, textures.TextureSet(archive, 128))
            terrain = Terrain(db, -4, -4, -2, -2)
            lighting = weather(read_ini(), "Clear")
            walk = (-4 * CELL_SIZE, -4 * CELL_SIZE, -1 * CELL_SIZE, -1 * CELL_SIZE)
            def cell(file):
                return converter.exterior_cell(-3, -3, terrain, walk, lighting, True, "Balmora", file)
            baseline = cell("real_mesh")
            chains = mesh_chains(db, archive, baseline["refs"])
            assert len(chains) == 1 and len(chains[0][1]) == 3
            made = {}
            def convert(choices, filename):
                with converter.mesh_choices(choices):
                    made[filename] = cell(filename)
                return made[filename]
            geometry = build_mesh_geometry(chains, baseline["file"], baseline, convert)
            for filename, result in {baseline["file"]: baseline, **made}.items():
                (out / "cells" / (filename + ".json")).write_text(json.dumps({"refs": result["refs"]}))
            older_file = next(row["file"] for row in geometry["profiles"] if row["versions"] == (1,))
            walls = [ref for ref in baseline["refs"] if ref["id"].lower() == key]
            older = [ref for ref in made[older_file]["refs"] if ref["id"].lower() == key]
            assert len(walls) == len(older) == 14
            assert any(a.get("col") != b.get("col") or a.get("bbox") != b.get("bbox")
                       for a, b in zip(walls, older))
            # The source choice remains in the cell cache, and an exception restores the view.
            with converter.mesh_choices({chains[0][0]: chains[0][1][1]}):
                before = converter.cached
                cell(older_file)
                assert converter.cached == before + 1
            try:
                with converter.mesh_choices({chains[0][0]: None}):
                    assert not converter.arch.exists(chains[0][0])
                    raise RuntimeError("intentional")
            except RuntimeError:
                pass
            assert converter.arch is archive and converter.npcs.arch is archive
            with converter.mesh_choices({chains[0][0]: None}):
                absent = cell("real_absent_mesh")
            missing_walls = [ref for ref in absent["refs"] if ref["id"].lower() == key]
            assert len(missing_walls) == 14
            assert all("col" not in ref and "ranges" not in ref and "bbox" not in ref for ref in missing_walls)
            invalid = paths[1] / "meshes/x/source_wall.nif"
            invalid.write_bytes(b"not a nif")
            try:
                with converter.mesh_choices({chains[0][0]: chains[0][1][1]}):
                    cell("real_corrupt_mesh")
                raise AssertionError("Corrupt owned mesh accepted")
            except RuntimeError as error:
                assert "source-owned mesh" in str(error)
            invalid.write_bytes(other)
            assert converter.arch is archive
            (out / "game.json").write_text(json.dumps({"cell": "Balmora", "chargen": False,
                "cells": [{"name": "Balmora", "file": "real_mesh", "interior": False, "grid": [-3, -3]}]}))
            (out / "game_mesh_geometry.json").write_text(json.dumps({"mesh_geometry": [{"id": "real_mesh", **geometry}]}))
            env = os.environ.copy()
            env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(out), MW3DS_DISABLED_ESP_IDS="b",
                       MW3DS_OBJECT_GEOMETRY_CELL="real_mesh", MW3DS_OBJECT_GEOMETRY_LOAD="1")
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=45)
            assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
            counts = [line.split("\t")[2:] for line in result.stdout.splitlines()
                      if line.startswith("OBJECTGEOMETRY\t")]
            assert len(counts) == 3 and counts[0] == counts[2] and counts[0] != counts[1], counts
            print("real Balmora: 14 same-path walls, native geometry/collision three-reload counts", counts, "PASS")


if __name__ == "__main__":
    main()
