"""A converted pack must retain the dependency IDs needed by the 3DS Mods list."""

import json
import struct
import sys
import tempfile
import unittest
import numpy as np
from collections import OrderedDict
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from level import cell_header_metadata, cell_header_record, interior_header_geometry_key, modular_mods, pathgrid_entry, region_entry  # noqa: E402
from build_game import enchantments, skill_entry  # noqa: E402
from convert_cell import index_reference_variants, select_cell_reference_variants, terrain_shapes  # noqa: E402
from mwfiles import Record, cell_refs, load_db  # noqa: E402
from prepare_plugins import CellHeaderHistory, ReferenceHistory, apply_cell_moves, merge_cell  # noqa: E402
from terrain import Terrain, VERTS  # noqa: E402


class ModularModsTests(unittest.TestCase):
    def test_startup_sources_include_each_provider(self):
        def startup(name, source):
            subs = [("NAME", name.encode() + b"\0")]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("SSCR", 0, subs)

        with patch("mwfiles.read_records", return_value=iter([
            startup("Core", ""), startup("Shared", "esp_a"),
            startup("Shared", "esp_b"), startup("OnlyA", "esp_a"),
        ])):
            db = load_db("fixture.esm")
        self.assertEqual(db["SSCR"], ["Core", "Shared", "OnlyA"])
        self.assertEqual(db["sscr_sources"], {"core": [""], "shared": ["esp_a", "esp_b"],
                                               "onlya": ["esp_a"]})

    def test_enchantment_versions_keep_prior_effects(self):
        def enchant(source, cost):
            subs = [("NAME", b"test_enchant\0"), ("ENDT", struct.pack("<3I", 2, cost, 100))]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("ENCH", 0, subs)

        with patch("mwfiles.read_records", return_value=iter([enchant("", 10), enchant("esp_a", 20),
                                                               enchant("esp_b", 30)])):
            db = load_db("fixture.esm")
        self.assertEqual(db["ENCH"]["test_enchant"].get("ENDT"), struct.pack("<3I", 2, 30, 100))
        self.assertEqual([(source, struct.unpack("<I", rec.get("ENDT")[4:8])[0])
                          for source, rec in db["enchantment_variants"]["test_enchant"]],
                         [("", 10), ("esp_a", 20), ("esp_b", 30)])
        self.assertEqual(enchantments(db, {"item": {"ench": "test_enchant"}})["test_enchant"]["cost"], 30)

    def test_cell_header_history_restores_flags_and_region(self):
        import base64
        version = {"flags": 0, "subs": [
            ["NAME", base64.b64encode(b"\0").decode()],
            ["DATA", base64.b64encode(struct.pack("<Iii", 6, -7, -9)).decode()],
            ["RGNN", base64.b64encode(b"Bitter Coast Region\0").decode()],
        ]}
        record = cell_header_record(version)
        self.assertEqual(cell_header_metadata(record, "ext_m7_m9"),
                         {"file": "ext_m7_m9", "nosleep": True, "region": "bitter coast region", "name": ""})

    def test_interior_header_geometry_ignores_unused_water_height(self):
        def interior(flags, height):
            return Record("CELL", 0, [("DATA", struct.pack("<I", flags)),
                                      ("AMBI", b"\x10" * 16),
                                      ("WHGT", struct.pack("<f", height))])
        self.assertEqual(interior_header_geometry_key(interior(1, 0.0)),
                         interior_header_geometry_key(interior(1, 200.0)))
        self.assertNotEqual(interior_header_geometry_key(interior(3, 0.0)),
                            interior_header_geometry_key(interior(3, 200.0)))

    def test_land_texture_override_changes_converted_shape(self):
        class Archive:
            @staticmethod
            def exists(_):
                return False

        class Textures:
            @staticmethod
            def request(*_):
                return None

        height = np.zeros((VERTS, VERTS), dtype=np.int8)
        record = {"VHGT": np.float32(0).tobytes() + height.tobytes(),
                  "VTEX": np.full(256, 8, dtype="<u2").tobytes()}
        db = {"LAND": {(0, 0): record}, "LTEX": {7: "latest.tga"}}
        terrain = Terrain(db, 0, 0, 0, 0)
        args = (db, Archive(), terrain, 0, 0, True, np.ones(3), np.ones(3), Textures())
        self.assertEqual({s["tex"] for s in terrain_shapes(*args)}, {"textures\\latest.dds"})
        self.assertEqual({s["tex"] for s in terrain_shapes(*args, {7: "earlier.tga"})},
                         {"textures\\earlier.dds"})

    def test_land_texture_versions_keep_prior_names(self):
        def texture(source, name):
            subs = [("INTV", struct.pack("<i", 42)), ("DATA", name.encode() + b"\0")]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("LTEX", 0, subs)

        with patch("mwfiles.read_records", return_value=iter([texture("", "base.tga"),
                                                               texture("esp_a", "a.tga"),
                                                               texture("esp_b", "b.tga")])):
            db = load_db("fixture.esm")
        self.assertEqual(db["LTEX"][42], "b.tga")
        self.assertEqual(db["ltex_variants"][42], [("", "base.tga"),
                                                    ("esp_a", "a.tga"), ("esp_b", "b.tga")])

    def test_land_versions_keep_prior_height_records(self):
        def land(source, height):
            subs = [("INTV", struct.pack("<ii", -7, -9)), ("VHGT", struct.pack("<f", height))]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("LAND", 0, subs)

        with patch("mwfiles.read_records", return_value=iter([land("", 10), land("esp_a", 40),
                                                               land("esp_b", 70)])):
            db = load_db("fixture.esm")
        chain = db["land_variants"][(-7, -9)]
        self.assertEqual([source for source, _ in chain], ["", "esp_a", "esp_b"])
        self.assertEqual([struct.unpack("<f", record.get("VHGT"))[0] for _, record in chain],
                         [10, 40, 70])

    def test_cell_header_history_ignores_ref_only_edits(self):
        def cell(extra=()):
            return Record("CELL", 0, [("NAME", b"\0"), ("DATA", struct.pack("<Iii", 0, 2, 3)), *extra])

        headers = CellHeaderHistory()
        base = cell([("RGNN", b"West Gash\0")])
        first = merge_cell(base, cell([("RGNN", b"Bitter Coast\0")]),
                           "A.esp", ["Morrowind.esm"], {}, "esp_a", header_history=headers)
        second = merge_cell(first, cell([("NAM0", struct.pack("<I", 7))]),
                            "B.esp", ["Morrowind.esm"], {}, "esp_b",
                            header_history=headers)
        merge_cell(second, cell([("WHGT", struct.pack("<f", 128.0))]),
                   "C.esp", ["Morrowind.esm"], {}, "esp_c", header_history=headers)
        chain = headers.export()[0]["versions"]
        self.assertEqual([version["source"] for version in chain], ["", "esp_a", "esp_c"])
        self.assertEqual(len(headers.export()), 1)
        added = CellHeaderHistory()
        merge_cell(None, cell(), "A.esp", [], {}, "esp_a", header_history=added)
        self.assertEqual(added.export()[0]["versions"][0]["source"], "esp_a")

    def test_path_grid_versions_keep_prior_navigation_points(self):
        def path(source, x):
            subs = [("DATA", struct.pack("<ii", -3, -3)),
                    ("PGRP", struct.pack("<3iBBH", x, 20, 30, 0, 0, 0))]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("PGRD", 0, subs)

        with patch("mwfiles.read_records", return_value=iter([path("", 10), path("esp_a", 40),
                                                               path("esp_b", 70)])):
            db = load_db("fixture.esm")
        chain = db["pgrd_variants"][(-3, -3)]
        self.assertEqual([source for source, _ in chain], ["", "esp_a", "esp_b"])
        self.assertEqual([pathgrid_entry(pg, (-3, -3))["points"][0][0] for _, pg in chain],
                         [-3 * 8192 + 10, -3 * 8192 + 40, -3 * 8192 + 70])

    def test_cell_reference_history_keeps_overrides_deletions_and_moves(self):
        def cell(grid, ref_id, name, deleted=False):
            block = [("FRMR", struct.pack("<I", ref_id)), ("NAME", name.encode() + b"\0"),
                     ("DATA", struct.pack("<6f", 1, 2, 3, 0, 0, 0))]
            if deleted:
                block.append(("DELE", b"\0\0\0\0"))
            return Record("CELL", 0, [("NAME", b"\0"), ("DATA", struct.pack("<Iii", 0, *grid)), *block])

        first, second = (0, 0), (1, 0)
        cells = {first: cell(first, 100, "base_crate"), second: cell(second, 200, "base_lamp")}
        origins = {first: {"morrowind.esm": {100: 100}},
                   second: {"morrowind.esm": {200: 200}}}
        history = ReferenceHistory()
        cells[first] = merge_cell(cells[first], cell(first, 0x01000064, "new_crate"),
                                  "A.esp", ["Morrowind.esm"], origins[first], "esp_a", history)
        cells[first] = merge_cell(cells[first], cell(first, 0x01000064, "new_crate", True),
                                  "B.esp", ["Morrowind.esm"], origins[first], "esp_b", history)
        move = [(first, [("FRMR", struct.pack("<I", 0x010000c8)), ("NAME", b"moved_lamp\0"),
                         ("DATA", struct.pack("<6f", 4, 5, 6, 0, 0, 0))])]
        apply_cell_moves(cells, origins, OrderedDict(), second, move,
                         "C.esp", ["Morrowind.esm"], "esp_c", history)
        rows = history.export()
        self.assertEqual(len(rows), 2)
        crate, lamp = rows
        self.assertEqual([v["source"] for v in crate["versions"]], ["", "esp_a", "esp_b"])
        self.assertEqual([v["deleted"] for v in crate["versions"]], [False, False, True])
        self.assertEqual([v["cell"] for v in lamp["versions"]], [[1, 0], [0, 0]])
        self.assertEqual([v["source"] for v in lamp["versions"]], ["", "esp_c"])
        indexed = index_reference_variants(rows)
        first_refs = select_cell_reference_variants(cell_refs(cells[first]), first, indexed)
        second_refs = select_cell_reference_variants(cell_refs(cells[second]), second, indexed)
        self.assertEqual([(r["id"], r["version"]) for r in first_refs],
                         [("moved_lamp", 1), ("base_crate", 0), ("new_crate", 1)])
        self.assertEqual([(r["id"], r["version"]) for r in second_refs], [("base_lamp", 0)])

    def test_skill_versions_restore_progress_rates(self):
        def record(source, rate):
            subs = [("INDX", struct.pack("<i", 0)),
                    ("SKDT", struct.pack("<ii4f", 1, 2, rate, 1, 1, 1)),
                    ("DESC", f"rate {rate}".encode() + b"\0")]
            if source:
                subs.append(("MWMD", source.encode() + b"\0"))
            return Record("SKIL", 0, subs)

        records = [record("", 0.1), record("esp_a", 0.4), record("esp_b", 0.7)]
        with patch("mwfiles.read_records", return_value=iter(records)):
            db = load_db("fixture.esm")
        chain = db["skill_variants"][0]
        self.assertEqual([source for source, _ in chain], ["", "esp_a", "esp_b"])
        self.assertEqual([skill_entry(rec)["use"][0] for _, rec in chain], [0.1, 0.4, 0.7])

    def test_region_versions_keep_weather_and_ambient_from_each_source(self):
        def record(name, source, clear, sound):
            return Record("REGN", 0, [("NAME", b"Balmora\0"), ("FNAM", name.encode() + b"\0"),
                                      ("WEAT", bytes([clear, 100 - clear])),
                                      ("BNAM", b"rat\0"),
                                      ("SNAM", sound.encode().ljust(32, b"\0") + bytes([clear])),
                                      *(([("MWMD", source.encode() + b"\0")]) if source else [])])

        records = [record("core", "", 10, "wind_core"),
                   record("A", "esp_a", 40, "wind_a"),
                   record("B", "esp_b", 70, "wind_b")]
        with patch("mwfiles.read_records", return_value=iter(records)):
            db = load_db("fixture.esm")
        chain = db["region_variants"]["balmora"]
        self.assertEqual([source for source, _ in chain], ["", "esp_a", "esp_b"])
        self.assertEqual([region_entry(rec)["chances"][0] for _, rec in chain], [10, 40, 70])
        self.assertEqual(region_entry(db["region_records"]["balmora"])["ambient"],
                         [["wind_b", 70]])

    def test_exports_esp_master_ids_in_load_order(self):
        plugins = [
            {"name": "Tribunal.esm", "id": "", "masters": ["Morrowind.esm"]},
            {"name": "Base.esp", "id": "esp_base", "masters": ["Morrowind.esm"]},
            {"name": "Child.esp", "id": "esp_child", "masters": ["Tribunal.esm", "BASE.ESP"]},
        ]
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            (stage / "load-order.json").write_text(json.dumps({"plugins": plugins}), encoding="utf-8")
            self.assertEqual(modular_mods(stage), [
                {"id": "esp_base", "name": "Base.esp", "masters": [], "records": 0},
                {"id": "esp_child", "name": "Child.esp", "masters": ["esp_base"], "records": 0},
            ])
            plugins[2]["masters"] = ["Missing.esp"]
            (stage / "load-order.json").write_text(json.dumps({"plugins": plugins}), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "unknown master"):
                modular_mods(stage)


if __name__ == "__main__":
    unittest.main()
