"""Asset ownership, fallback and same-path texture replacement with real files."""

import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from mwfiles import Archives, Record  # noqa: E402
from prepare_plugins import encode_record, stage  # noqa: E402
import textures  # noqa: E402


def write_file(root, name, data):
    path = root.joinpath(*name.replace("/", "\\").split("\\"))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def write_bsa(path, files):
    """Minimal valid TES3 archive, including the hash table and data offsets."""
    names, name_offsets, entries, data = bytearray(), [], [], bytearray()
    for name, content in files.items():
        name_offsets.append(len(names))
        names.extend(name.lower().replace("/", "\\").encode("latin-1") + b"\0")
        entries.extend((len(content), len(data)))
        data.extend(content)
    count = len(files)
    path.write_bytes(struct.pack("<3I", 0x100, count * 12 + len(names), count)
                     + struct.pack(f"<{count * 2}I", *entries)
                     + struct.pack(f"<{count}I", *name_offsets)
                     + names + bytes(count * 8) + data)


def layer_manifest(base, layers):
    (base.parent / "asset-layers.json").write_text(json.dumps([
        {"path": str(path), "sources": sources} for path, sources in layers
    ]), encoding="utf-8")


class ArchiveSourceTests(unittest.TestCase):
    def test_bsa_and_loose_fallback_all_four_choices(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-archive-") as temp:
            root = Path(temp)
            base, a, b = (root / name for name in ("Data Files", "A", "B"))
            for directory in (base, a, b):
                directory.mkdir()
            write_bsa(base / "Morrowind.bsa", {"meshes/tower.nif": b"core"})
            write_bsa(a / "A.bsa", {"meshes/tower.nif": b"A", "meshes/addon.nif": b"A only"})
            write_bsa(b / "B.bsa", {"meshes/tower.nif": b"B", "meshes/priority.nif": b"B archive"})
            write_file(base, "Meshes/Priority.nif", b"core loose")
            for directory, data in ((base, b"core image"), (a, b"A image"), (b, b"B image")):
                write_file(directory, "Textures/Stone.dds", data)
            layer_manifest(base, [(a, ["esp_a"]), (b, ["esp_b"])])
            archive = Archives(data_files=base, overlays=[a, b])
            versions = archive.versions("MESHES/TOWER.NIF")
            self.assertEqual([v.sources for v in versions], [("",), ("esp_a",), ("esp_b",)])
            self.assertEqual([v.read() for v in versions], [b"core", b"A", b"B"])
            for disabled, expected in (((), b"B"), (("esp_b",), b"A"),
                                       (("esp_a",), b"B"), (("esp_a", "esp_b"), b"core")):
                selected = archive.with_disabled(disabled)
                self.assertEqual(selected.read("Meshes/Tower.nif"), expected)
                image = {b"core": b"core image", b"A": b"A image", b"B": b"B image"}[expected]
                self.assertEqual(selected.read("textures\\stone.dds"), image)
                self.assertEqual(selected.exists("meshes/addon.nif"), "esp_a" not in disabled)
                self.assertEqual("meshes\\addon.nif" in selected.names(), "esp_a" not in disabled)
                # The cached name set must have the same selection on a second call.
                self.assertEqual("meshes\\addon.nif" in selected.names(), "esp_a" not in disabled)
            self.assertEqual(archive.read("meshes/tower.nif"), b"B")
            self.assertEqual(archive.read("meshes/priority.nif"), b"core loose")

    def test_staging_keeps_shared_providers_and_legacy_list(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-stage-assets-") as temp:
            root = Path(temp)
            base, shared = root / "base", root / "shared"
            (base / "Data Files").mkdir(parents=True)
            shared.mkdir()
            (base / "Morrowind.ini").write_text("[General]\n", encoding="utf-8")
            (base / "Data Files/Morrowind.esm").write_bytes(encode_record(Record("TES3", 0, [])))
            write_file(shared, "Meshes/shared.nif", b"shared mesh")
            entries = []
            for name, source in (("A.esp", "esp_a"), ("B.esp", "esp_b")):
                plugin = root / name
                plugin.write_bytes(encode_record(Record("TES3", 0, [("MAST", b"Morrowind.esm\0")])))
                entries.append({"path": name, "id": source, "assets": ["shared"]})
            manifest = root / "manifest.json"
            manifest.write_text(json.dumps({"load_order": entries}), encoding="utf-8")
            out = root / "staged"
            stage(manifest, base, out)
            self.assertEqual(json.loads((out / "asset-overlays.json").read_text()), [str(shared.resolve())])
            self.assertEqual(json.loads((out / "asset-layers.json").read_text()),
                             [{"path": str(shared.resolve()), "sources": ["esp_a", "esp_b"]}])
            with patch("mwfiles.OVERLAYS", []):
                archive = Archives(data_files=out / "Data Files")
            for disabled in ((), ("esp_a",), ("esp_b",)):
                self.assertEqual(archive.with_disabled(disabled).read("meshes/shared.nif"), b"shared mesh")
            absent = archive.with_disabled(("esp_a", "esp_b"))
            self.assertFalse(absent.exists("meshes/shared.nif"))
            with self.assertRaises(FileNotFoundError):
                absent.read("meshes/shared.nif")

    def test_legacy_assets_remain_available_and_paths_stay_relative(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-legacy-assets-") as temp:
            root = Path(temp)
            base, overlay = root / "Data Files", root / "overlay"
            base.mkdir()
            overlay.mkdir()
            write_file(overlay, "Meshes/legacy.nif", b"legacy")
            archive = Archives(data_files=base, overlays=[overlay], disabled_sources=("esp_a", ""))
            self.assertEqual(archive.selected("Meshes/legacy.nif").sources, ("",))
            self.assertEqual(archive.read("meshes/legacy.nif"), b"legacy")
            self.assertEqual(archive.read("meshes//legacy.nif"), b"legacy")
            self.assertFalse(archive.exists(""))
            for name in ("../secret", "/meshes/x.nif", "C:/secret", "meshes/../secret"):
                with self.assertRaises(ValueError):
                    archive.read(name)

    def test_same_path_texture_bytes_invalidate_cache_and_missing_source_clears_output(self):
        with tempfile.TemporaryDirectory(prefix="mw3ds-texture-source-") as temp:
            root = Path(temp)
            base, overlay = root / "Data Files", root / "overlay"
            for directory in (base, overlay):
                (directory / "textures").mkdir(parents=True)
            source = base / "textures/test.png"
            replacement = overlay / "textures/test.png"
            Image.new("RGB", (32, 32), "red").save(source)
            Image.new("RGB", (32, 32), "green").save(replacement)
            layer_manifest(base, [(overlay, ["esp_a"])])
            archive = Archives(data_files=base, overlays=[overlay])
            with patch.object(textures, "OUT", root / "out"), patch.object(textures, "CACHE", root / "cache.json"):
                def encode(selected):
                    collection = textures.TextureSet(selected, 32)
                    name = collection.request("textures\\test.png", 32, False)
                    stats = collection.encode()
                    output = textures.tex_path(name)
                    return stats, output, hashlib.sha256(output.read_bytes()).hexdigest() if output.exists() else None
                initial, output, green = encode(archive)
                self.assertEqual(initial["encoded"], 1)
                self.assertEqual(encode(archive)[0]["encoded"], 0)
                previous_time = replacement.stat().st_mtime_ns
                Image.new("RGB", (32, 32), "blue").save(replacement)
                os.utime(replacement, ns=(previous_time, previous_time))
                changed, _, blue = encode(archive)
                self.assertEqual(changed["encoded"], 1)
                self.assertNotEqual(green, blue)
                fallback, _, red = encode(archive.with_disabled(("esp_a",)))
                self.assertEqual(fallback["encoded"], 1)
                self.assertNotEqual(red, blue)
                self.assertEqual(encode(archive)[2], blue)
                replacement.unlink()
                source.unlink()
                missing, _, digest = encode(archive)
                self.assertEqual(len(missing["failed"]), 1)
                self.assertIsNone(digest)
                self.assertFalse(output.exists())
                self.assertNotIn(output.name, json.loads((root / "cache.json").read_text()))


if __name__ == "__main__":
    unittest.main()
