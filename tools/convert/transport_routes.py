"""Build a compact map overlay from converted in-game travel services.

This uses the game's NPC travel records and placed NPC references. It does not
copy Advanced World Map scripts or make unavailable destinations traversable.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import zlib


KINDS = {"Caravaner": "strider", "Shipmaster": "boat", "Guild Guide": "guild", "Gondolier": "gondola"}


def read_json(path: Path):
    data = path.read_bytes()
    return json.loads(zlib.decompress(data[8:]) if data.startswith(b"MWZ1") else data)


def convert(data: Path, output: Path) -> tuple[int, dict[str, int]]:
    game = read_json(data / "game.json")
    labels = game["map"]["labels"]
    by_name = {label["text"].casefold(): label for label in labels}
    interiors = {cell["file"]: cell["interior"] for cell in game["cells"]}
    services = {}
    for path in sorted(data.glob("game_actors_*.json")):
        for actor in read_json(path).get("actors", []):
            if actor.get("class") in KINDS and actor.get("travel"):
                services[actor["id"].casefold()] = actor

    def named_cell(name: str):
        key = name.casefold()
        matches = [label for label in labels if key == label["text"].casefold()
                   or key.startswith(label["text"].casefold() + ",")
                   or key.startswith(label["text"].casefold() + " ")]
        return max(matches, key=lambda label: len(label["text"])) if matches else None

    def nearest(pos):
        x, y = pos[:2]
        label = min(labels, key=lambda l: (l["x"] - x) ** 2 + (l["y"] - y) ** 2)
        return label if (label["x"] - x) ** 2 + (label["y"] - y) ** 2 <= 16000 ** 2 else None

    def normalize(label, kind):
        if label and kind != "gondola" and label["text"].startswith("Vivec,"):
            return by_name.get("vivec", label)
        return label

    routes = set()
    for path in sorted((data / "cells").rglob("*.json")):
        cell = read_json(path)
        cell_name = cell.get("name", "")
        interior = interiors.get(path.stem)
        for ref in cell.get("refs", []):
            actor = services.get(ref.get("id", "").casefold())
            if not actor or interior is None:
                continue
            kind = KINDS[actor["class"]]
            source = normalize(named_cell(cell_name) if interior else nearest(ref["pos"]), kind)
            if not source:
                continue
            for dest in actor["travel"]:
                target = normalize(named_cell(dest["cell"]) if dest.get("cell") else nearest(dest["pos"]), kind)
                if not target or target["text"] == source["text"]:
                    continue
                names = sorted((source["text"], target["text"]))
                routes.add((kind, names[0], names[1]))

    counts = {kind: 0 for kind in KINDS.values()}
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", encoding="utf-8", newline="\n") as file:
        file.write("# MW3DS transport routes v1; type, from, to, x0, y0, x1, y1\n")
        for kind, first, second in sorted(routes):
            a, b = by_name[first.casefold()], by_name[second.casefold()]
            file.write(f"{kind}\t{first}\t{second}\t{a['x']:.0f}\t{a['y']:.0f}\t{b['x']:.0f}\t{b['y']:.0f}\n")
            counts[kind] += 1
    return len(routes), counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    count, counts = convert(args.data, args.output)
    print(f"Transport map: {count} route links ({counts})")
