"""Count record overlaps in a selected ESP load order before modular conversion.

The report stays local; pass private game and mod folders at the command line.
"""

from __future__ import annotations

import argparse
import json
import struct
from collections import Counter
from pathlib import Path

from mwfiles import read_records
from prepare_plugins import split_cell


def record_key(record, dialogue):
    tag = record.tag
    if tag in {"TES3", "CELL"}:
        return None
    if tag == "DIAL":
        kind = (record.get("DATA") or b"\0")[0]
        return (tag, record.id.casefold(), kind)
    if tag == "INFO":
        return (tag, dialogue, (record.zstr("INAM") or "").casefold()) if dialogue else None
    if tag == "SCPT":
        return (tag, (record.get("SCHD") or b"")[:32].split(b"\0", 1)[0].lower())
    if tag in {"LAND", "PGRD"}:
        data = record.get("INTV" if tag == "LAND" else "DATA")
        return (tag, struct.unpack_from("<ii", data)) if data and len(data) >= 8 else None
    if tag in {"MGEF", "SKIL"}:
        data = record.get("INDX")
        return (tag, struct.unpack_from("<i", data)[0]) if data and len(data) >= 4 else None
    return (tag, record.id.casefold()) if record.id else None


def audit(order, game_dir, mods_dir):
    last_owner = {}
    overlaps = Counter()
    ref_changes = Counter()
    for name in order:
        path = game_dir / name
        if not path.is_file():
            path = mods_dir / name
        if not path.is_file():
            raise FileNotFoundError(name)
        optional = path.suffix.casefold() == ".esp"
        dialogue = None
        counts = Counter()
        for record in read_records(path):
            if record.tag == "DIAL":
                dialogue = record_key(record, None)
            if record.tag == "CELL":
                _, refs = split_cell(record)
                if optional:
                    for block in refs:
                        ref = struct.unpack("<I", block[0][1])[0]
                        ref_changes[(name, "override" if ref >> 24 else "new")] += 1
                continue
            key = record_key(record, dialogue)
            if key is None:
                continue
            owner = last_owner.get(key)
            if optional:
                counts["records"] += 1
                if owner is not None and owner != name:
                    overlaps[(name, "esp" if owner.lower().endswith(".esp") else "core", record.tag)] += 1
            last_owner[key] = name
        if optional:
            print(f"{name}: {counts['records']} records, "
                  f"{sum(n for (mod, _, _), n in overlaps.items() if mod == name)} top-level overlaps, "
                  f"{ref_changes[(name, 'new')]} new refs, {ref_changes[(name, 'override')]} ref overrides")
    print("Top-level overlaps with another ESP:", sum(n for (_, owner, _), n in overlaps.items() if owner == "esp"))
    print("Top-level overlaps with core:", sum(n for (_, owner, _), n in overlaps.items() if owner == "core"))
    print("ESP-to-ESP types:", dict(Counter({tag: sum(n for (_, owner, t), n in overlaps.items()
                                                 if owner == "esp" and t == tag)
                                              for _, owner, tag in overlaps if owner == "esp"})))
    print("ESP-to-core types:", dict(Counter({tag: sum(n for (_, owner, t), n in overlaps.items()
                                                  if owner == "core" and t == tag)
                                               for _, owner, tag in overlaps if owner == "core"})))
    print("ESP reference overrides:", sum(n for (_, kind), n in ref_changes.items() if kind == "override"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--load-order-json", required=True, type=Path)
    parser.add_argument("--game-dir", required=True, type=Path)
    parser.add_argument("--mods-dir", required=True, type=Path)
    args = parser.parse_args()
    order = json.loads(args.load_order_json.read_text(encoding="utf-8"))["load_order"]
    audit(order, args.game_dir, args.mods_dir)
