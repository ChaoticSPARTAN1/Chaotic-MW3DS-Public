"""Cached geometry must follow the actual asset bytes and presence decisions."""

import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from mwfiles import Archives, Record  # noqa: E402


class DependencyTests(unittest.TestCase):
    def test_texture_cache_can_create_its_parent(self):
        import textures

        with tempfile.TemporaryDirectory(prefix="mw3ds-fresh-texture-cache-") as temp:
            root = Path(temp)
            cache = root / "out" / "texture_cache.json"
            with patch.object(textures, "CACHE", cache), patch.object(textures, "OUT", root / "export"):
                textures.TextureSet(None).encode()
            self.assertEqual(json.loads(cache.read_text(encoding="utf-8")), {})

    def test_content_presence_and_nested_capture(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-asset-dependency-") as temp:
            root = Path(temp).resolve()
            (root / "meshes").mkdir()
            file = root / "meshes/mesh.nif"
            file.write_bytes(b"first")
            archive = Archives(data_files=root, overlays=[])
            with archive.capture_dependencies() as outer:
                with archive.capture_dependencies() as inner:
                    self.assertEqual(archive.read("Meshes/mesh.nif"), b"first")
                    self.assertTrue(archive.exists("meshes/mesh.nif"))
                self.assertFalse(archive.exists("meshes/later.nif"))
            self.assertEqual(outer["meshes\\mesh.nif"], inner["meshes\\mesh.nif"])
            self.assertEqual(inner["meshes\\mesh.nif"]["sha256"], hashlib.sha256(b"first").hexdigest())
            self.assertTrue(archive.dependencies_current(outer))
            previous_time = file.stat().st_mtime_ns
            file.write_bytes(b"other")  # same length and restored timestamp
            os.utime(file, ns=(previous_time, previous_time))
            self.assertFalse(archive.dependencies_current(outer))
            file.write_bytes(b"first")
            self.assertTrue(archive.dependencies_current(outer))
            (root / "meshes/later.nif").write_bytes(b"new")
            self.assertFalse(archive.dependencies_current(outer))
            self.assertFalse(archive.dependencies_current(None))

    def test_missing_read_and_changed_source_selection(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-asset-source-dependency-") as temp:
            root = Path(temp).resolve()
            base, overlay = root / "Data Files", root / "overlay"
            for directory in (base, overlay):
                (directory / "meshes").mkdir(parents=True)
            (base / "meshes/mesh.nif").write_bytes(b"base")
            (overlay / "meshes/mesh.nif").write_bytes(b"modded")
            (root / "asset-layers.json").write_text(json.dumps([
                {"path": str(overlay), "sources": ["a"]}]), encoding="utf-8")
            archive = Archives(data_files=base, overlays=[overlay])
            with archive.capture_dependencies() as dependencies:
                archive.read("meshes/mesh.nif")
                with self.assertRaises(FileNotFoundError):
                    archive.read("meshes/missing.nif")
            self.assertEqual(dependencies["meshes\\missing.nif"], {"exists": False})
            self.assertTrue(archive.dependencies_current(dependencies))
            self.assertFalse(archive.with_disabled(["a"]).dependencies_current(dependencies))

    def test_failed_scope_does_not_keep_collecting(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-asset-scope-") as temp:
            root = Path(temp).resolve()
            archive = Archives(data_files=root, overlays=[])
            with self.assertRaises(RuntimeError):
                with archive.capture_dependencies() as dependencies:
                    archive.exists("meshes/first.nif")
                    raise RuntimeError("conversion failed")
            archive.exists("meshes/second.nif")
            self.assertEqual(set(dependencies), {"meshes\\first.nif"})


def real_check():
    from convert_cell import Converter
    import convert_cell
    from level import read_ini, weather
    import mwfiles
    from mwfiles import load_db
    from terrain import CELL_SIZE, Terrain
    import textures
    from npc import NpcBuilder

    db = load_db()
    original = Archives()
    key = "ex_hlaalu_wall_01"
    original_record = db["objects"][key]
    first = original.read("meshes\\" + original_record.zstr("MODL"))
    other = original.read("meshes\\x\\Ex_hlaalu_buttress_03.NIF")
    alias = "x\\mw3ds_cache_test.nif"
    db["objects"][key] = Record(original_record.tag, original_record.flags,
                               [(tag, alias.encode() + b"\0" if tag == "MODL" else data)
                                for tag, data in original_record.subs])
    with tempfile.TemporaryDirectory(prefix="mw3ds-real-mesh-cache-") as temp:
        root = Path(temp).resolve()
        overlay = root / "overlay"
        mesh = overlay / "meshes/x/mw3ds_cache_test.nif"
        mesh.parent.mkdir(parents=True)
        mesh.write_bytes(first)
        archive = Archives(overlays=[*mwfiles.OVERLAYS, overlay])
        skeleton_file = overlay / "meshes/cache_skeleton.nif"
        skeleton_file.write_bytes(original.read("meshes/base_anim.nif"))
        builder = NpcBuilder(archive, {}, {}, [])
        first_pose = builder.skeleton("meshes/cache_skeleton.nif")
        with archive.capture_dependencies() as skeleton_dependencies:
            assert builder.skeleton("meshes/cache_skeleton.nif") is first_pose
        assert "sha256" in skeleton_dependencies["meshes\\cache_skeleton.nif"]
        skeleton_file.write_bytes(original.read("meshes/base_animkna.nif"))
        assert builder.skeleton("meshes/cache_skeleton.nif") is not first_pose
        assert not archive.dependencies_current(skeleton_dependencies)
        out = root / "data"
        with patch.object(convert_cell, "OUT", out), patch.object(textures, "OUT", out):
            converter = Converter(db, archive, textures.TextureSet(archive, 128))
            terrain = Terrain(db, -4, -4, -2, -2)
            lighting = weather(read_ini(), "Clear")
            walk = (-4 * CELL_SIZE, -4 * CELL_SIZE, -1 * CELL_SIZE, -1 * CELL_SIZE)
            def convert():
                return converter.exterior_cell(-3, -3, terrain, walk, lighting, True, "Balmora", "asset_cache")
            base = convert()
            cell = out / "cells/asset_cache.cel"
            baseline = cell.read_bytes()
            metadata = converter.cache_dir / "asset_cache.json"
            dependencies = json.loads(metadata.read_text())["asset_dependencies"]
            self_mesh = dependencies["meshes\\x\\mw3ds_cache_test.nif"]
            assert self_mesh["sha256"] == hashlib.sha256(first).hexdigest()
            convert()
            assert converter.cached == 1
            timestamp = mesh.stat().st_mtime_ns
            mesh.write_bytes(other)
            os.utime(mesh, ns=(timestamp, timestamp))
            changed = convert()
            assert converter.cached == 1 and cell.read_bytes() != baseline
            before_refs = [ref for ref in base["refs"] if ref["id"].lower() == key]
            after_refs = [ref for ref in changed["refs"] if ref["id"].lower() == key]
            assert len(before_refs) == len(after_refs) == 14
            assert any(a.get("bbox") != b.get("bbox") or a.get("col") != b.get("col")
                       for a, b in zip(before_refs, after_refs))
            convert()
            assert converter.cached == 2
            mesh.unlink()
            missing = convert()
            assert converter.cached == 2
            assert all("bbox" not in ref and "col" not in ref for ref in missing["refs"]
                       if ref["id"].lower() == key)
            mesh.write_bytes(first)
            convert()
            assert converter.cached == 2 and cell.read_bytes() == baseline
            convert()
            assert converter.cached == 3
            alias_record = db["objects"][key]
            db["objects"][key] = Record(original_record.tag, original_record.flags,
                                       [(tag, b"x\\Ex_hlaalu_buttress_03.NIF\0" if tag == "MODL" else data)
                                        for tag, data in original_record.subs])
            convert()
            assert converter.cached == 3 and cell.read_bytes() != baseline
            db["objects"][key] = alias_record
            convert()
            assert converter.cached == 3 and cell.read_bytes() == baseline
            # Old metadata cannot prove that its NIF bytes still match.
            legacy = json.loads(metadata.read_text())
            legacy.pop("asset_dependencies")
            metadata.write_text(json.dumps(legacy), encoding="utf-8")
            convert()
            assert converter.cached == 3
            metadata.write_text("{", encoding="utf-8")
            convert()
            assert converter.cached == 3 and cell.read_bytes() == baseline
            cell.write_bytes(baseline[:32])
            convert()
            assert converter.cached == 3 and cell.read_bytes() == baseline
            from level import compress_file
            compress_file(cell)
            assert cell.read_bytes()[:4] == b"MWZ1"
            convert()
            assert converter.cached == 4
            cell.write_bytes(cell.read_bytes()[:8])
            convert()
            assert converter.cached == 4 and cell.read_bytes() == baseline
        print("real Balmora cache: mesh changes, malformed metadata, raw and compressed truncation PASS")


if __name__ == "__main__":
    result = unittest.TextTestRunner().run(unittest.defaultTestLoader.loadTestsFromTestCase(DependencyTests))
    if not result.wasSuccessful():
        sys.exit(1)
    if os.environ.get("MW3DS_ASSET_CACHE_REAL_STAGE"):
        real_check()
