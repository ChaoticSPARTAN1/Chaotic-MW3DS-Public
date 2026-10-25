"""Guided, local-only GOTY/mod conversion into an MW3DS SD data pack.

No source game files are placed in this repository's tracked files or in a
shareable release. The output lives under the ignored .tools directory.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from collections import deque
from pathlib import Path

from prepare_plugins import masters

ROOT = Path(__file__).resolve().parents[2]
PACKS = Path(os.environ.get("MW3DS_PACKS_DIR", ROOT / ".tools" / "user-packs"))
SUFFIXES = {".esp", ".esm"}
WINDOWS_DEVICE_NAMES = {"con", "prn", "aux", "nul", *(f"com{i}" for i in range(1, 10)),
                        *(f"lpt{i}" for i in range(1, 10))}


def safe_pack_name(value: str) -> str:
    name = re.sub(r"[^A-Za-z0-9_-]+", "-", value.strip()).strip("-_")[:48].rstrip("-_")
    if not name:
        raise ValueError("Pack name needs at least one letter or number")
    if name.casefold() in WINDOWS_DEVICE_NAMES:
        name = f"{name}-pack"
    return name


def choose_folder(title: str) -> Path:
    try:
        from tkinter import Tk, filedialog
    except ImportError as error:
        raise ValueError(f"Folder picker unavailable; pass a path on the command line: {error}") from error
    root = Tk()
    root.withdraw()
    try:
        result = filedialog.askdirectory(title=title, mustexist=True)
    finally:
        root.destroy()
    if not result:
        raise ValueError("Folder selection cancelled")
    return Path(result).resolve()


def choose_previous_pack() -> str | None:
    if not PACKS.is_dir():
        return None
    choices = sorted((path for path in PACKS.iterdir() if path.is_dir() and
                      (path / "manifest.json").is_file() and
                      re.fullmatch(r"[A-Za-z0-9_-]{1,48}", path.name)),
                     key=lambda path: path.stat().st_mtime, reverse=True)[:30]
    if not choices:
        return None
    print("\nStart from an earlier pack selection? Press Enter for a new selection.")
    for number, path in enumerate(choices, 1):
        status = "ready" if (path / "READY.txt").is_file() else "previous selection"
        print(f"  {number:>2}. {path.name} [{status}]")
    answer = input("Previous pack number [new]: ").strip()
    if not answer:
        return None
    if not answer.isdigit() or not 1 <= int(answer) <= len(choices):
        raise ValueError("Choose a displayed previous pack number or press Enter")
    return choices[int(answer) - 1].name


def game_files(game_dir: Path) -> dict[str, Path]:
    data = game_dir / "Data Files"
    if not data.is_dir() or not (game_dir / "Morrowind.ini").is_file():
        raise ValueError("Select the Morrowind GOTY installation folder containing Morrowind.ini and Data Files")
    files = {path.name.casefold(): path for path in data.iterdir() if path.is_file()}
    required = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")
    missing = [name for name in required if name.casefold() not in files]
    if missing:
        raise ValueError("GOTY installation is missing: " + ", ".join(missing))
    return files


def catalog(mods_dir: Path) -> tuple[list[Path], list[Path]]:
    plugins, lua = [], []
    for path in sorted(mods_dir.rglob("*"), key=lambda p: str(p).casefold()):
        if path.is_symlink():
            continue
        if path.is_file():
            if path.suffix.casefold() in SUFFIXES and path.name.casefold() != "morrowind.esm":
                plugins.append(path)
            elif path.suffix.casefold() == ".omwscripts":
                lua.append(path)
    return plugins, lua


def select(items: list[Path], label: str, tokens: str | None, interactive: bool,
           previous: list[Path] | None = None) -> list[Path]:
    if not items:
        return []
    if tokens is None and interactive:
        print(f"\n{label} found ({len(items)}). Type numbers in your intended order, 'all', or 'none':")
        for number, path in enumerate(items, 1):
            print(f"  {number:>3}. {path.name}  [{path.parent}]")
        if previous:
            print("Previous selection: " + ", ".join(str(items.index(path) + 1) for path in previous))
            tokens = input(f"Select {label} (Enter keeps previous): ").strip()
        else:
            tokens = input(f"Select {label}: ").strip()
    if tokens in (None, "") and previous:
        return previous[:]
    if tokens is None:
        return []
    if tokens.casefold() == "all":
        return items[:]
    if tokens.casefold() in {"none", ""}:
        return []
    selected = []
    for raw in re.split(r"[,\s]+", tokens):
        try:
            number = int(raw)
        except ValueError as error:
            raise ValueError(f"Invalid {label} selection {raw!r}; use numbers, all, or none") from error
        if not 1 <= number <= len(items) or items[number - 1] in selected:
            raise ValueError(f"Invalid or duplicate {label} number: {number}")
        selected.append(items[number - 1])
    return selected


def previous_selection(pack_name: str, available: list[Path], descriptors: list[Path]) -> tuple[list[Path], list[Path]]:
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,48}", pack_name):
        raise ValueError("--based-on must name an existing local pack")
    manifest = PACKS / pack_name / "manifest.json"
    if not manifest.is_file():
        raise ValueError(f"Previous pack manifest not found: {manifest}")
    config = json.loads(manifest.read_text(encoding="utf-8"))

    def match(entries: list[str], choices: list[Path], label: str) -> list[Path]:
        result = []
        for original in entries:
            path = Path(original)
            if not path.is_absolute():
                path = (manifest.parent / path).resolve()
            exact = [choice for choice in choices if choice.resolve() == path.resolve()]
            candidates = exact or [choice for choice in choices if choice.name.casefold() == path.name.casefold()]
            if len(candidates) != 1:
                raise ValueError(f"Previous {label} {path.name!r} is missing or ambiguous in the chosen mod folder")
            if candidates[0] not in result:
                result.append(candidates[0])
        return result

    plugins = [item["path"] for item in config.get("load_order", [])
               if Path(item["path"]).name.casefold() not in ("tribunal.esm", "bloodmoon.esm")]
    return match(plugins, available, "plugin"), match(config.get("lua_order", []), descriptors, "Lua descriptor")


def ordered_plugins(selected: list[Path], available: list[Path], base: dict[str, Path]) -> tuple[list[Path], list[str]]:
    by_name: dict[str, list[Path]] = {}
    for path in [*(path for path in base.values() if path.suffix.casefold() in SUFFIXES), *available]:
        choices = by_name.setdefault(path.name.casefold(), [])
        if all(previous.resolve() != path.resolve() for previous in choices):
            choices.append(path)
    chosen: dict[str, Path] = {path.name.casefold(): path for path in selected}
    if len(chosen) != len(selected):
        raise ValueError("Selected plugins contain duplicate filenames")
    chosen.update({name: base[name] for name in ("tribunal.esm", "bloodmoon.esm")})
    added = []
    visiting, visited = set(), set()
    result = []

    def visit(name: str) -> None:
        if name == "morrowind.esm" or name in visited:
            return
        if name in visiting:
            raise ValueError(f"Cyclic plugin masters near {name}")
        path = chosen.get(name)
        if path is None:
            options = by_name.get(name, [])
            if len(options) > 1:
                raise ValueError(f"Master {name} has multiple copies; select the one you intend to use")
            path = options[0] if options else None
        if path is None:
            raise ValueError(f"Missing master {name}; put it in the mod folder or game installation")
        if name not in chosen:
            chosen[name] = path
            added.append(path.name)
        visiting.add(name)
        for master in masters(path):
            visit(master.casefold())
        visiting.remove(name)
        visited.add(name)
        result.append(path)

    for name in ("tribunal.esm", "bloodmoon.esm"):
        visit(name)
    for path in selected:
        visit(path.name.casefold())
    return result, added


def make_manifest(game_dir: Path, mods_dir: Path, name: str, plugins: str | None,
                  lua: str | None, interactive: bool, yes: bool = False,
                  based_on: str | None = None) -> tuple[Path, Path, dict]:
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,48}", name):
        raise ValueError("Pack name must use 1-48 letters, numbers, dashes, or underscores")
    base = game_files(game_dir)
    available, descriptors = catalog(mods_dir)
    previous_plugins, previous_lua = previous_selection(based_on, available, descriptors) if based_on else ([], [])
    selected = select(available, "ESP/ESM plugins", plugins, interactive, previous_plugins)
    selected_lua = select(descriptors, "OpenMW Lua descriptors", lua, interactive, previous_lua)
    ordered, added = ordered_plugins(selected, available, base)
    if added:
        print("Included required masters: " + ", ".join(added))
    if selected_lua:
        print("OpenMW Lua sources will be staged; native features and Lua API support are partial.")
    print("\nResolved plugin order:")
    for number, path in enumerate(ordered, 1):
        print(f"  {number:>3}. {path.name}")
    if interactive and not yes and input("Create this pack? [y/N]: ").strip().casefold() not in {"y", "yes"}:
        raise ValueError("Pack creation cancelled")
    pack_dir = PACKS / name
    serial = 2
    while pack_dir.exists():
        suffix = f"-{serial}"
        pack_dir = PACKS / f"{name[:48 - len(suffix)]}{suffix}"
        serial += 1
    pack_dir.mkdir(parents=True)
    entries = []
    for path in ordered:
        item = {"path": str(path)}
        if not path.is_relative_to(game_dir / "Data Files"):
            item["assets"] = str(path.parent)
        entries.append(item)
    manifest = {
        "source_profile": name,
        "game_dir": str(game_dir),
        "mods_dir": str(mods_dir),
        "load_order": entries,
        "lua_order": [str(path) for path in selected_lua],
        "omitted_openmw_lua": [path.name for path in selected_lua],
    }
    manifest_path = pack_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (pack_dir / "INCOMPLETE.txt").write_text(
        "Conversion has not finished. Do not copy this pack to an SD card.\n", encoding="utf-8")
    return pack_dir, manifest_path, manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, help="Your Morrowind GOTY installation folder")
    parser.add_argument("--mods-dir", type=Path, help="Folder containing your unpacked mods")
    parser.add_argument("--name", help="Safe name for this SD data pack")
    parser.add_argument("--based-on", help="Start with selections from an earlier local pack name")
    parser.add_argument("--plugins", help="Comma-separated displayed plugin numbers, in desired order, or all/none")
    parser.add_argument("--lua", help="Comma-separated displayed .omwscripts numbers, or all/none")
    parser.add_argument("--manifest-only", action="store_true", help="Write and validate a manifest without converting")
    parser.add_argument("--modular-esps", action=argparse.BooleanOptionalAction, default=None,
                        help="Retain plugin choices for Mods > Plugins on the 3DS (private preview)")
    parser.add_argument("--yes", action="store_true", help="Accept the displayed order without a final prompt")
    args = parser.parse_args()
    # --yes is for unattended runs and must never open an input prompt.
    interactive = sys.stdin.isatty() and not args.yes
    based_on = args.based_on or (choose_previous_pack() if interactive else None)
    previous = {}
    if based_on:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,48}", based_on):
            raise ValueError("--based-on must name an existing local pack")
        prior_manifest = PACKS / based_on / "manifest.json"
        if not prior_manifest.is_file():
            raise ValueError(f"Previous pack manifest not found: {prior_manifest}")
        previous = json.loads(prior_manifest.read_text(encoding="utf-8"))
    saved_game = Path(previous["game_dir"]) if previous.get("game_dir") else None
    saved_mods = Path(previous["mods_dir"]) if previous.get("mods_dir") else None
    if based_on and interactive and not args.game_dir and not args.mods_dir and saved_game and saved_mods:
        print(f"Previous GOTY folder: {saved_game}\nPrevious mod folder: {saved_mods}")
        if input("Use these folders? [Y/n]: ").strip().casefold() in {"n", "no"}:
            saved_game = saved_mods = None
    if args.yes and not args.game_dir and not (saved_game and saved_game.is_dir()):
        raise ValueError("--yes needs --game-dir or a previous pack with a usable GOTY folder")
    if args.yes and not args.mods_dir and not (saved_mods and saved_mods.is_dir()):
        raise ValueError("--yes needs --mods-dir or a previous pack with a usable mod folder")
    game_dir = (args.game_dir or (saved_game if saved_game and saved_game.is_dir() else None) or
                choose_folder("Select your Morrowind GOTY installation")).resolve()
    mods_dir = (args.mods_dir or (saved_mods if saved_mods and saved_mods.is_dir() else None) or
                choose_folder("Select a folder containing your unpacked mods")).resolve()
    if not mods_dir.is_dir():
        raise ValueError(f"Mod folder does not exist: {mods_dir}")
    suggested = f"{based_on}-updated" if based_on else "goty-mods"
    name = args.name or (input(f"Pack name [{suggested}]: ").strip() or suggested if interactive else suggested)
    if not name:
        raise ValueError("Provide a pack name with --name")
    safe_name = safe_pack_name(name)
    if safe_name != name:
        print(f"Using SD-safe pack name: {safe_name}")
    pack_dir, manifest, profile = make_manifest(game_dir, mods_dir, safe_name, args.plugins, args.lua,
                                                interactive, args.yes, based_on)
    modular = args.modular_esps if args.modular_esps is not None else previous.get('modular_esps', False)
    if not isinstance(modular, bool):
        raise ValueError('The previous pack modular_esps choice must be true or false')
    if interactive and args.modular_esps is None:
        answer = input('Enable on-device plugin choices? ' + ('[Y/n]: ' if modular else '[y/N]: ')).strip().casefold()
        if answer:
            modular = answer in {'y', 'yes'}
    profile['modular_esps'] = bool(modular)
    manifest.write_text(json.dumps(profile, indent=2) + '\n', encoding='utf-8')
    print(f"\nManifest: {manifest}")
    if args.manifest_only:
        return 0
    stage = pack_dir / "stage"
    output = pack_dir / "data"
    output.mkdir(parents=True, exist_ok=True)
    (output / "INCOMPLETE.txt").write_text(
        "Conversion has not finished. Do not install this data folder.\n", encoding="utf-8")
    subprocess.run([sys.executable, str(ROOT / "tools" / "convert" / "prepare_plugins.py"),
                    "--manifest", str(manifest), "--base", str(game_dir), "--out", str(stage)], check=True)
    overlays = json.loads((stage / "asset-overlays.json").read_text(encoding="utf-8"))
    environment = os.environ.copy()
    environment.update(MW3DS_MORROWIND_DIR=str(stage), MW3DS_OUT=str(output),
                       MW3DS_OVERLAY_DIRS=";".join(overlays))
    conversion_log = pack_dir / "conversion.log"
    recent = deque(maxlen=20)
    cells = 0
    with conversion_log.open("w", encoding="utf-8") as log:
        with subprocess.Popen([sys.executable, "-u", str(ROOT / "tools" / "convert" / "level.py"), "--world",
                               *(['--modular-esps'] if modular else [])],
                              cwd=ROOT, env=environment, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace") as process:
            assert process.stdout is not None
            for line in process.stdout:
                log.write(line)
                recent.append(line.rstrip())
                if line.startswith("converting "):
                    print(line.rstrip(), flush=True)
                if ".cel:" in line:
                    cells += 1
                    if cells % 100 == 0:
                        print(f"Converted {cells} cells...", flush=True)
            code = process.wait()
    if code:
        raise RuntimeError(f"Game conversion failed (exit {code}). See {conversion_log}\n" + "\n".join(recent))
    shutil.copy2(stage / "load-order.json", output / "load-order.json")
    if profile["lua_order"]:
        subprocess.run([sys.executable, str(ROOT / "tools" / "convert" / "stage_lua.py"),
                        "--manifest", str(manifest), "--out", str(output)], check=True, env=environment)
    from mod_catalog import build as build_mod_catalog
    build_mod_catalog(manifest, output)
    asset_roots = [game_dir / "Data Files", mods_dir, mods_dir / "Data Files",
                   *(Path(path) for path in overlays)]
    compass_locations = output / "lua" / "scripts" / "skyrim_compass" / "map_markers.lua"
    if compass_locations.is_file():
        from location_styles import convert as convert_location_styles, stage_icons as stage_compass_icons
        count = convert_location_styles(compass_locations, output / "location-styles.tsv")
        print(f"Native compass location styles: {count} places")
        for asset_root in asset_roots:
            icon_root = asset_root / "Textures" / "icons" / "skyrim_compass"
            if (icon_root / "loc_settlement.dds").is_file():
                icons = stage_compass_icons(compass_locations, icon_root, output)
                print(f"Private compass artwork: {icons} icons")
                break
    # Quest Markers Plus supplies generated stage/object YAML in questData.
    # Convert its positional leads into a small native index when present.
    for asset_root in asset_roots:
        quest_data = asset_root / "questData"
        if all((quest_data / name).is_file() for name in ("info.yaml", "quests.yaml", "questObjects.yaml")):
            from quest_targets import convert as convert_quest_targets
            count, quests = convert_quest_targets(quest_data, output / "quest-targets.tsv")
            print(f"Native quest leads: {count} targets for {quests} quests")
            break
    if any(not (output / relative).is_file() for relative in
           ("game.json", "load-order.json", "game_objects_0.json", "cells/skel_0.skl")):
        raise RuntimeError(f"Conversion did not produce a complete pack: {output}")
    (output / "INCOMPLETE.txt").unlink()
    (output / "READY.txt").write_text(
        "This private MW3DS data pack completed PC conversion. Do not share its assets.\n",
        encoding="utf-8")
    (pack_dir / "INCOMPLETE.txt").unlink()
    (pack_dir / "READY.txt").write_text(
        "SD data pack is complete on this PC. It contains private game/mod assets; do not share it.\n",
        encoding="utf-8")
    print(f"\nSD data pack: {pack_dir / 'data'}")
    print("This folder stays on your PC until you explicitly install it on your SD card.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Error: {error}", file=sys.stderr)
        raise SystemExit(1) from error
