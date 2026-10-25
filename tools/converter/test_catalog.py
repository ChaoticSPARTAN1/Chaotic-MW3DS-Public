"""Check that defaults do not enable absent, ambiguous, disabled or Lua sources."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from catalog_model import COMPATIBILITY, default_plugins, load_catalog, scan_sources, source_status
from catalog_model import valid_link


class DefaultCatalogTests(unittest.TestCase):
    def test_reference_catalog_is_explicitly_partial(self):
        rows = load_catalog()
        self.assertEqual(len(rows), 32)
        self.assertEqual(sum(row['default'] and row['kind'] == 'plugin' for row in rows), 17)
        self.assertEqual(sum(row['default'] and row['kind'] == 'lua' for row in rows), 13)
        self.assertEqual(sum(not row['default'] for row in rows), 2)
        self.assertIn('PROTOTYPE / WORK IN PROGRESS', COMPATIBILITY)
        self.assertIn('not a guarantee', COMPATIBILITY)
        self.assertIn('does not enable .omwscripts', COMPATIBILITY)

    def test_only_supplied_unique_default_plugins_are_selected_in_order(self):
        rows = load_catalog()
        expected = [row['filename'] for row in rows if row['kind'] == 'plugin' and row['default']][:2]
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            for name in [*reversed(expected), 'Money Generator.ESP', 'Completionist.omwscripts', 'Unknown.esp']:
                (folder / name).write_text('synthetic fixture', encoding='utf-8')
            sources = scan_sources(folder)
            self.assertEqual(default_plugins(rows, sources), expected)
            (folder / 'duplicate').mkdir()
            (folder / 'duplicate' / expected[0]).write_text('duplicate fixture', encoding='utf-8')
            sources = scan_sources(folder)
            self.assertEqual(default_plugins(rows, sources), expected[1:])
            row = next(row for row in rows if row['filename'] == expected[0])
            self.assertEqual(source_status(row, sources, True), 'Multiple copies — review')

    def test_missing_and_lua_are_not_misreported_as_enabled(self):
        rows = load_catalog()
        self.assertEqual(default_plugins(rows, {}), [])
        lua = next(row for row in rows if row['kind'] == 'lua')
        self.assertEqual(source_status(lua, {}, True), 'Not supplied')
        self.assertEqual(source_status(lua, {}, False), 'Choose mods folder')
        sources = {lua['filename'].casefold(): [Path(lua['filename'])]}
        self.assertEqual(source_status(lua, sources, True), 'Found; Lua not enabled')
        self.assertEqual(default_plugins(rows, sources), [])

    def test_every_reference_has_consistent_safe_links(self):
        for row in load_catalog():
            for key in ('source_url', 'download_url', 'permissions_url'):
                self.assertTrue(valid_link(row[key]))
            self.assertTrue(row['redistribution'])
        self.assertFalse(valid_link('file:///private.txt'))
        credential_url = 'https://' + 'user:password@github.com/project'
        self.assertFalse(valid_link(credential_url))
        self.assertFalse(valid_link('https://github.com.example.invalid/project'))


if __name__ == '__main__':
    unittest.main()
