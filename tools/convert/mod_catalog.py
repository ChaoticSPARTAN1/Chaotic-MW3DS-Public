"""Build an honest on-device inventory of selected and inactive source mods.

Converted ESP records, native features and staged Lua sources have different
support levels. Keep that distinction visible, and never enable an inactive mod.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
from pathlib import Path

BASE_MASTERS = {"morrowind.esm", "tribunal.esm", "bloodmoon.esm"}


def build(manifest: Path, output: Path) -> list[dict]:
    config = json.loads(manifest.read_text(encoding="utf-8"))
    order = json.loads((output / "load-order.json").read_text(encoding="utf-8"))
    plugins = {row["name"].casefold(): row for row in order.get("plugins", [])}
    converted_order = {name.casefold() for name in order.get("load_order", [])}
    selected = {Path(row["path"]).name.casefold() for row in config.get("load_order", [])}
    selected_lua = {Path(row).name.casefold() for row in config.get("lua_order", [])}
    lua_file = output / "lua" / "load-order.json"
    staged_lua = {row["name"].casefold() for row in json.loads(lua_file.read_text(encoding="utf-8")).get("lua_order", [])} if lua_file.is_file() else set()
    order["staged_openmw_lua"] = [Path(row).name for row in config.get("lua_order", []) if Path(row).name.casefold() in staged_lua]
    order["omitted_openmw_lua"] = [Path(row).name for row in config.get("lua_order", []) if Path(row).name.casefold() not in staged_lua]
    (output / "load-order.json").write_text(json.dumps(order, indent=2) + "\n", encoding="utf-8")
    # Preserve discovery beyond the chosen load order, including disabled sources.
    sources: dict[str, Path] = {}
    roots = [Path(config["mods_dir"])] if config.get("mods_dir") else []
    paths = [Path(row["path"]) for row in config.get("load_order", [])]
    paths += [Path(row) for row in config.get("lua_order", [])]
    for root in roots:
        paths += sorted(root.rglob("*"), key=lambda p: str(p).casefold())
    for path in paths:
        if not path.is_absolute():
            path = manifest.parent / path
        name = path.name.casefold()
        if path.suffix.casefold() not in {".esp", ".esm", ".omwscripts"} or name in BASE_MASTERS or not path.is_file():
            continue
        if name in sources and sources[name].resolve() != path.resolve() and sources[name].read_bytes() != path.read_bytes():
            raise ValueError(f"Conflicting mod sources: {path.name}")
        sources.setdefault(name, path)
    archive = output / "mod-sources"
    archive.mkdir(parents=True, exist_ok=True)
    rows = []
    for name, path in sources.items():
        lua = path.suffix.casefold() == ".omwscripts"
        enabled = name in (selected_lua if lua else selected)
        plugin = plugins.get(name, {})
        present = name in staged_lua if lua else bool(plugin.get("id")) or bool(plugin and name in converted_order)
        status = ("Lua sources; native/API support partial" if lua else "Converted plugin records") if enabled and present else "Off in source profile; source stored" if not enabled else "Selected source; conversion missing"
        shutil.copy2(path, archive / path.name)
        rows.append({"name": path.name, "kind": "lua" if lua else "plugin",
                     "id": plugin.get("id", ""), "enabled": enabled,
                     "converted": present, "status": status,
                     "source": "mod-sources/" + path.name,
                     "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
    (output / "mod-catalog.json").write_text(json.dumps({"version": 1, "mods": rows}, indent=2) + "\n", encoding="utf-8")
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    rows = build(args.manifest.resolve(), args.out.resolve())
    print(f"Mod inventory: {len(rows)} entries; {sum(row['enabled'] for row in rows)} selected")
