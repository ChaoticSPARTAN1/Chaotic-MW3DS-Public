"""Inventory regressions: disabled files stay disabled and staging is explicit."""
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

MODULE = Path(__file__).resolve().parents[1] / "convert" / "mod_catalog.py"
spec = importlib.util.spec_from_file_location("mod_catalog", MODULE)
catalog = importlib.util.module_from_spec(spec)
spec.loader.exec_module(catalog)


class CatalogTests(unittest.TestCase):
    def test_selected_and_disabled_sources_are_preserved_without_enabling(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            mods, out = root / "mods", root / "out"
            mods.mkdir(); out.mkdir(); (out / "lua").mkdir()
            for name, data in [("Chillrend.ESP", b"selected"), ("Money Generator.ESP", b"disabled"),
                               ("Map.omwscripts", b"PLAYER: scripts/map.lua"),
                               ("Gridmap.omwscripts", b"PLAYER: scripts/grid.lua")]:
                (mods / name).write_bytes(data)
            manifest = root / "manifest.json"
            manifest.write_text(json.dumps({"mods_dir": str(mods), "load_order": [{"path": str(mods / "Chillrend.ESP")}],
                                            "lua_order": [str(mods / "Map.omwscripts")]}))
            (out / "load-order.json").write_text(json.dumps({"plugins": [{"name": "Chillrend.ESP", "id": "esp_chillrend"}], "omitted_openmw_lua": ["Map.omwscripts"]}))
            (out / "lua" / "load-order.json").write_text(json.dumps({"lua_order": [{"name": "Map.omwscripts"}]}))
            rows = {row["name"]: row for row in catalog.build(manifest, out)}
            self.assertEqual(len(rows), 4)
            self.assertTrue(rows["Chillrend.ESP"]["converted"])
            self.assertTrue(rows["Map.omwscripts"]["converted"])
            self.assertFalse(rows["Money Generator.ESP"]["enabled"])
            self.assertFalse(rows["Gridmap.omwscripts"]["enabled"])
            self.assertEqual((out / rows["Money Generator.ESP"]["source"]).read_bytes(), b"disabled")
            self.assertEqual(json.loads((out / "load-order.json").read_text())["omitted_openmw_lua"], [])
            # A source file existing alone must never be reported as converted.
            (out / "lua" / "load-order.json").unlink()
            rows = {row["name"]: row for row in catalog.build(manifest, out)}
            self.assertFalse(rows["Map.omwscripts"]["converted"])
            self.assertEqual(json.loads((out / "load-order.json").read_text())["omitted_openmw_lua"], ["Map.omwscripts"])
            # Earlier merged packs have no switch ID for most plugins.
            (out / "load-order.json").write_text(json.dumps({"plugins": [{"name": "Chillrend.ESP", "id": "", "records": 3}], "load_order": ["Chillrend.ESP"]}))
            rows = {row["name"]: row for row in catalog.build(manifest, out)}
            self.assertTrue(rows["Chillrend.ESP"]["converted"])


if __name__ == "__main__":
    unittest.main()
