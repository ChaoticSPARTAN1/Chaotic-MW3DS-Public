"""Extract the private Completionist quest catalog for the native touch menu.

The Lua source is data supplied by the user's mod installation. The resulting
TSV stays in the private SD pack; neither source nor catalog is committed.
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path


ENTRY = re.compile(r"(?ms)^    \{\s*\n(.*?)^    \},?\s*$")
FIELD = re.compile(r'^\s*(id|name|category|subcategory|text|master)\s*=\s*"((?:[^"\\]|\\.)*)"', re.M)


def convert(source: Path, output: Path) -> int:
    rows = []
    for match in ENTRY.finditer(source.read_text(encoding="utf-8-sig")):
        fields = {name: value.replace(r'\"', '"').replace(r'\n', ' ')
                  for name, value in FIELD.findall(match.group(1))}
        if not all(fields.get(name) for name in ("id", "name", "category")):
            continue
        row = [fields.get(name, "") for name in
               ("id", "name", "category", "subcategory", "text")]
        rows.append("\t".join(value.replace("\t", " ").replace("\r", " ").replace("\n", " ")
                              for value in row))
    if not rows:
        raise ValueError(f"No Completionist quests found in {source}")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("MW3DS-COMP-1\n" + "\n".join(rows) + "\n", encoding="utf-8")
    return len(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    print(f"Native Completionist: {convert(args.source, args.out)} curated quests")
