"""Refresh object and spell-effect icons in an already converted private data pack."""

import argparse
import json
from pathlib import Path
import struct
import zlib

from mwfiles import Archives, DATA_FILES, read_records
import uiassets


def load(path):
    raw = path.read_bytes()
    if raw.startswith(b"MWZ1"):
        raw = zlib.decompress(raw[8:])
    return json.loads(raw)


def save(path, data):
    raw = json.dumps(data, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    packed = zlib.compress(raw, 9)
    output = b"MWZ1" + struct.pack("<I", len(raw)) + packed if len(packed) + 8 < len(raw) else raw
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_bytes(output)
    temp.replace(path)


def refresh(data_dir):
    data_dir = data_dir.resolve()
    game_path = data_dir / "game.json"
    ui_path = data_dir / "game_ui.json"
    parts = sorted(data_dir.glob("game_objects*.json"))
    if not game_path.is_file() or not ui_path.is_file() or not parts:
        raise ValueError(f"Not a converted game pack: {data_dir}")
    game, ui = load(game_path), load(ui_path)
    objects = [load(path) for path in parts]
    effects = game["magic_effects"]
    for record in read_records(DATA_FILES / "Morrowind.esm", {"MGEF"}):
        icon = record.zstr("ITEX")
        if icon:
            key = str(struct.unpack("<i", record.get("INDX"))[0])
            if key in effects:
                effects[key]["icon"] = icon.lower()
    uiassets.OUT = data_dir
    uiassets.UI_DIR = data_dir / "ui"
    meta, count, missing = uiassets.build_icons(Archives(),
        [obj for part in objects for obj in part["objects"].values()], effects)
    ui["ui"]["icons"] = meta
    save(game_path, game)
    save(ui_path, ui)
    for path, part in zip(parts, objects):
        save(path, part)
    print(f"{data_dir}: {count} icons, {len(meta['pages'])} pages, "
          f"{sum('ic' in effect for effect in effects.values())} spell effects with icons; "
          f"{len(missing)} missing source icons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data_dir", type=Path)
    refresh(parser.parse_args().data_dir)
