"""Stage OpenMW Lua sources beside a converted MW3DS data pack.

This preserves the selected .omwscripts order and source files for the native
runtime. It does not imply the OpenMW API calls in those scripts are supported.
"""

from __future__ import annotations

import argparse
import json
import shutil
from pathlib import Path


def _inside(root: Path, path: Path) -> bool:
    return path == root or root in path.parents


def stage(manifest: Path, output: Path) -> tuple[int, int]:
    config = json.loads(manifest.read_text(encoding="utf-8"))
    entries = config.get("lua_order", [])
    if not isinstance(entries, list):
        raise ValueError("lua_order must be a list of .omwscripts paths")

    descriptors: list[dict[str, object]] = []
    roots: list[Path] = []
    seen: set[str] = set()
    for entry in entries:
        if not isinstance(entry, str):
            raise ValueError("lua_order entries must be paths")
        path = Path(entry)
        if not path.is_absolute():
            path = manifest.parent / path
        path = path.resolve()
        if path.suffix.casefold() != ".omwscripts" or not path.is_file():
            raise ValueError(f"Missing OpenMW Lua descriptor: {path}")
        name = path.name.casefold()
        if name in seen:
            raise ValueError(f"Duplicate OpenMW Lua descriptor: {path.name}")
        seen.add(name)
        source_root = path.parent.resolve()
        scripts: list[dict[str, str]] = []
        for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            if ":" not in line:
                raise ValueError(f"{path.name}:{number}: expected FLAGS: script/path.lua")
            flags, relative = (part.strip() for part in line.split(":", 1))
            relative = relative.replace("\\", "/")
            script = (source_root / relative).resolve()
            if not flags or not relative.lower().endswith(".lua") or not _inside(source_root, script) or not script.is_file():
                raise ValueError(f"{path.name}:{number}: invalid Lua script: {relative}")
            scripts.append({"flags": flags, "path": relative})
        descriptors.append({"name": path.name, "scripts": scripts})
        if source_root not in roots:
            roots.append(source_root)

    target = output / "lua"
    target.mkdir(parents=True, exist_ok=True)
    for root in roots:
        source = root / "scripts"
        if not source.is_dir():
            raise ValueError(f"OpenMW Lua scripts directory missing: {source}")
        for file in source.rglob("*"):
            if file.is_symlink():
                raise ValueError(f"Symlink in OpenMW Lua source tree: {file}")
            if not file.is_file():
                continue
            relative = file.relative_to(root)
            destination = target / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            if destination.exists():
                if destination.read_bytes() != file.read_bytes():
                    raise ValueError(f"Conflicting OpenMW Lua source: {relative}")
            else:
                shutil.copy2(file, destination)
    for entry in entries:
        # Descriptor names are unique; the manifest is the authoritative order.
        source = Path(entry)
        if not source.is_absolute():
            source = manifest.parent / source
        shutil.copy2(source.resolve(), target / source.name)
    (target / "load-order.json").write_text(json.dumps({"lua_order": descriptors}, indent=2), encoding="utf-8")
    for entry in entries:
        source = Path(entry)
        if not source.is_absolute():
            source = manifest.parent / source
        if source.name.casefold() == "impact effects.omwscripts":
            from stage_impact import stage as stage_impact
            game_dir = Path(config["game_dir"]).resolve() if config.get("game_dir") else None
            stage_impact(source.resolve().parent, output, game_dir)
        elif source.name.casefold() == "completionist.omwscripts":
            from completionist_catalog import convert as convert_completionist
            catalog = source.resolve().parent / "scripts" / "Completionist" / "quests_mw.lua"
            count = convert_completionist(catalog, output / "completionist.tsv")
            print(f"Native Completionist: {count} curated quests")
    return len(descriptors), sum(len(item["scripts"]) for item in descriptors)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    count, scripts = stage(args.manifest.resolve(), args.out.resolve())
    print(f"Staged {count} OpenMW Lua descriptors and {scripts} script entries into {args.out / 'lua'}")


if __name__ == "__main__":
    main()
