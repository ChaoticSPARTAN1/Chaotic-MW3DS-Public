"""Verify that cell actor indices refer to their own records in a converted pack.

An isolated cell conversion can allocate fresh indices. Copying that cell into
an existing pack without preserving the pack's actor table changes its NPCs.
This read-only check accepts plain or MWZ1 JSON; no game data is bundled here.
"""
import argparse
import json
from pathlib import Path
import zlib


def read_json(path):
    raw = path.read_bytes()
    return json.loads(zlib.decompress(raw[8:]) if raw[:4] == b"MWZ1" else raw)


def check(data, cell=None):
    actors = []
    shards = sorted(data.glob("game_actors_*.json"),
                    key=lambda p: int(p.stem.rsplit("_", 1)[1]))
    if not shards:
        raise ValueError("No actor table shards found")
    for path in shards:
        actors.extend(read_json(path)["actors"])
    cells = read_json(data / "game.json")["cells"]
    if cell:
        cells = [c for c in cells if c["name"].casefold() == cell.casefold()
                 or c["file"] == cell]
        if not cells:
            raise ValueError("Requested cell is absent from the pack")
    checked = 0
    errors = []
    for entry in cells:
        stem = entry["file"]
        path = data / "cells" / f"{zlib.crc32(stem.encode('latin-1')) & 63:02x}" / (stem + ".json")
        if not path.exists():
            path = data / "cells" / (stem + ".json")
        if not path.exists():
            if cell:
                raise ValueError("Requested cell metadata is absent from the pack")
            continue  # An incomplete pack can legitimately omit this cell.
        for ref in read_json(path).get("refs", []):
            index = ref.get("actor", -1)
            if index < 0:
                continue
            checked += 1
            actual = actors[index]["id"] if index < len(actors) else "<out of range>"
            if actual.casefold() != ref["id"].casefold():
                errors.append(f"{entry['name']}: {ref['id']} -> actor {index}: {actual}")
    return checked, errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("--cell", help="Check one cell name or file stem")
    args = parser.parse_args()
    checked, errors = check(args.data, args.cell)
    for error in errors:
        print("FAIL:", error)
    print(f"{'FAIL' if errors else 'PASS'}: {checked} actor references, {len(errors)} identity errors")
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
