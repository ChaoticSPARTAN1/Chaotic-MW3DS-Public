"""Extract the selected compass pack's place categories into private native data.

This reads only static city/location table rows. It never executes Lua or copies
the pack's artwork into the source tree.
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path

from PIL import Image

from artassets import encode


ROW = re.compile(r'\{\s*name\s*=\s*"([^"\n]+)"\s*,\s*x\s*=\s*(-?\d+)\s*,\s*y\s*=\s*(-?\d+)\s*,\s*icon\s*=\s*"([^"\n]+)"\s*\}')
KINDS = {
    "loc_settlement": "settlement",
    "loc_diamond": "landmark",
    "loc_diamond_hollow": "ruin",
    "loc_temple": "temple",
    "loc_cave": "cave",
}
ICON_NAME = re.compile(r"[a-z0-9_]+\Z")


def convert(source: Path, output: Path) -> int:
    script = source.read_text(encoding="utf-8")
    # Ignore dynamically created UI and other scripts; only the two literal tables
    # before cityTextures contain the authored place categories.
    tables = script.split("local cityTextures", 1)[0]
    if "local cities" not in tables or "local locations" not in tables:
        raise ValueError("expected compass city and location tables")
    cities = tables.split("local cities = {", 1)[1].split("local locations =", 1)[0]
    locations = tables.split("local locations = {", 1)[1]
    rows: dict[str, tuple[str, str, str, str, str]] = {}
    for name, x, y, icon in ROW.findall(cities):
        if not any(ch in name for ch in "\t\r\n") and len(name) <= 80 and ICON_NAME.fullmatch(icon):
            rows[name.casefold()] = (name, "city", x, y, icon)
    for name, x, y, icon in ROW.findall(locations):
        if not any(ch in name for ch in "\t\r\n") and len(name) <= 80 and icon in KINDS:
            rows[name.casefold()] = (name, KINDS[icon], x, y, icon)
    if not rows:
        raise ValueError("no authored compass locations found")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("# place\tkind\tx\ty\ticon\n" + "".join(
        f"{name}\t{kind}\t{x}\t{y}\t{icon}\n"
        for _, (name, kind, x, y, icon) in sorted(rows.items())
    ), encoding="utf-8")
    return len(rows)


def stage_icons(source: Path, textures: Path, output: Path) -> int:
    """Convert the selected pack's own icons to private 3DS textures.

    Missing artwork leaves the native silhouette fallback in place. Only names
    literally listed in the city table or the five known location categories
    can be staged; source paths never come from arbitrary Lua expressions.
    """
    script = source.read_text(encoding="utf-8")
    tables = script.split("local cityTextures", 1)[0]
    cities = tables.split("local cities = {", 1)[1].split("local locations =", 1)[0]
    city_icons = {icon for _, _, _, icon in ROW.findall(cities) if ICON_NAME.fullmatch(icon)}
    files = [(textures / "cities" / f"{icon}.dds", output / "art" / "compass" / "cities" / f"{icon}.t3x")
             for icon in sorted(city_icons)]
    files.extend((textures / f"{icon}.dds", output / "art" / "compass" / f"{icon}.t3x")
                 for icon in KINDS)
    files.extend((textures / f"{icon}.dds", output / "art" / "compass" / f"{icon}.t3x")
                 for icon in ("quest_marker", "quest_marker1", "compass_bar", "notch", "notch_major"))
    count = 0
    for src, dst in files:
        if not src.is_file():
            continue
        with Image.open(src) as image:
            dst.parent.mkdir(parents=True, exist_ok=True)
            encode(image.convert("RGBA"), dst, True)
        count += 1
    return count


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--icons", type=Path, help="selected pack's Textures/icons/skyrim_compass folder")
    args = parser.parse_args()
    print(f"Native location styles: {convert(args.source, args.output)}")
    if args.icons:
        print(f"Private compass artwork: {stage_icons(args.source, args.icons, args.output.parent)} icons")
