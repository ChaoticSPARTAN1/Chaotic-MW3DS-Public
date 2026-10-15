"""Checks for the guided pack builder without requiring Morrowind assets."""

import sys
import contextlib
import io
import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from create_pack import choose_previous_pack, ordered_plugins, previous_selection, safe_pack_name, select, main  # noqa: E402
from prepare_plugins import plugin_id, tag_record  # noqa: E402
from mwfiles import Record  # noqa: E402


class PackOrderingTests(unittest.TestCase):
    def test_modular_choice_is_written_and_inherited_by_guided_builder(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary); game = root / 'Game'; mods = root / 'Mods'; packs = root / 'Packs'
            (game / 'Data Files').mkdir(parents=True); mods.mkdir()
            (game / 'Morrowind.ini').write_text('[Game Files]\nGameFile0=Morrowind.esm\n', encoding='ascii')
            for name in ('Morrowind.esm', 'Tribunal.esm', 'Bloodmoon.esm'):
                (game / 'Data Files' / name).write_bytes(struct.pack('<4sIII', b'TES3', 0, 0, 0))
            base = ['create_pack.py', '--game-dir', str(game), '--mods-dir', str(mods),
                    '--plugins', 'none', '--lua', 'none', '--manifest-only', '--yes']
            for name, extra, expected in (('modular', ['--modular-esps'], True),
                                           ('inherited', ['--based-on', 'modular'], True),
                                           ('merged', ['--based-on', 'modular', '--no-modular-esps'], False)):
                with patch('create_pack.PACKS', packs), patch.object(sys, 'argv', base + ['--name', name] + extra):
                    with contextlib.redirect_stdout(io.StringIO()): self.assertEqual(main(), 0)
                value = json.loads((packs / name / 'manifest.json').read_text(encoding='utf-8'))
                self.assertIs(value['modular_esps'], expected)

    def setUp(self):
        self.base = {
            "morrowind.esm": Path("game/Morrowind.esm"),
            "tribunal.esm": Path("game/Tribunal.esm"),
            "bloodmoon.esm": Path("game/Bloodmoon.esm"),
        }
        self.mod = Path("mods/House.esp")
        self.master = Path("mods/HouseAssets.esm")
        self.dependencies = {
            "tribunal.esm": ["Morrowind.esm"],
            "bloodmoon.esm": ["Morrowind.esm", "Tribunal.esm"],
            "houseassets.esm": ["Morrowind.esm", "Bloodmoon.esm"],
            "house.esp": ["HouseAssets.esm"],
        }

    def masters(self, path):
        return self.dependencies[path.name.casefold()]

    @patch("create_pack.masters")
    def test_required_master_is_added_before_dependent_plugin(self, read_masters):
        read_masters.side_effect = self.masters
        ordered, added = ordered_plugins([self.mod], [self.mod, self.master], self.base)
        self.assertEqual([path.name for path in ordered],
                         ["Tribunal.esm", "Bloodmoon.esm", "HouseAssets.esm", "House.esp"])
        self.assertEqual(added, ["HouseAssets.esm"])

    @patch("create_pack.masters")
    def test_missing_master_stops_pack_creation(self, read_masters):
        read_masters.side_effect = self.masters
        with self.assertRaisesRegex(ValueError, "Missing master houseassets.esm"):
            ordered_plugins([self.mod], [self.mod], self.base)

    @patch("create_pack.masters")
    def test_duplicate_selected_names_stop_pack_creation(self, read_masters):
        read_masters.side_effect = self.masters
        with self.assertRaisesRegex(ValueError, "duplicate filenames"):
            ordered_plugins([self.mod, Path("other/House.esp")],
                            [self.mod, Path("other/House.esp")], self.base)

    def test_previous_pack_selection_can_be_reused_or_overridden(self):
        with tempfile.TemporaryDirectory() as directory:
            packs = Path(directory)
            prior = packs / "prior"
            prior.mkdir()
            (prior / "manifest.json").write_text(json.dumps({
                "load_order": [
                    {"path": "game/Tribunal.esm"},
                    {"path": "mods/HouseAssets.esm"},
                    {"path": "mods/House.esp"},
                ],
                "lua_order": ["mods/Helper.omwscripts"],
            }))
            available = [self.mod, self.master]
            descriptors = [Path("mods/Helper.omwscripts")]
            with patch("create_pack.PACKS", packs):
                plugins, lua = previous_selection("prior", available, descriptors)
            self.assertEqual(plugins, [self.master, self.mod])
            self.assertEqual(lua, descriptors)
            self.assertEqual(select(available, "plugins", None, False, plugins), plugins)
            self.assertEqual(select(available, "plugins", "none", False, plugins), [])

    def test_pack_name_becomes_an_sd_safe_folder(self):
        self.assertEqual(safe_pack_name("Kevin's GOTY Mods"), "Kevin-s-GOTY-Mods")
        self.assertEqual(safe_pack_name("con"), "con-pack")
        self.assertLessEqual(len(safe_pack_name("a" * 90)), 48)

    def test_esp_provenance_ids_are_stable_and_distinguish_similar_names(self):
        first = plugin_id("My Great Mod.esp")
        self.assertEqual(first, plugin_id("MY GREAT MOD.ESP"))
        self.assertNotEqual(first, plugin_id("My-Great-Mod.esp"))
        self.assertLessEqual(len(plugin_id("a" * 100 + ".esp")), 48)

    def test_top_level_esp_records_keep_provenance(self):
        record = Record("WEAP", 0, [("NAME", b"sword\0")])
        self.assertEqual(tag_record(record, "esp_sword").get("MWMD"), b"esp_sword\0")
        self.assertIs(tag_record(record, ""), record)
        cell = Record("CELL", 0, [("NAME", b"House\0")])
        self.assertIs(tag_record(cell, "esp_sword"), cell)

    def test_guided_reuse_lists_an_existing_selection(self):
        with tempfile.TemporaryDirectory() as directory:
            prior = Path(directory) / "prior"
            prior.mkdir()
            (prior / "manifest.json").write_text("{}")
            with patch("create_pack.PACKS", Path(directory)), patch("builtins.input", return_value="1"):
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(choose_previous_pack(), "prior")


if __name__ == "__main__":
    unittest.main()
