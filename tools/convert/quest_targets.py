"""Build compact, stage-aware quest target hints from Quest Markers Plus data.

The generated TSV contains possible targets for the next stages of a quest the player
has already started. MW3DS reads one tracked quest at a time, avoiding the Lua
runtime and the multi-megabyte YAML tables on the 3DS.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from pathlib import Path
import math
import os
import tempfile

import yaml


def clean(value: object) -> str:
    return str(value).replace("\t", " ").replace("\r", " ").replace("\n", " ").strip()


def shared_progress(stage: object, quest_id: str = "") -> list[tuple[str, str, int]]:
    """Measurable conditions common to every OR branch of a destination stage.

    These conditions trigger the *next* journal stage. They are progress context,
    never a reason to hide its possible destinations. Other conditions may still
    be needed after the displayed count is reached.
    """
    if not isinstance(stage, dict):
        return []
    requirements = stage.get("requirements")
    if not isinstance(requirements, list) or not requirements:
        return []
    groups: list[set[tuple[str, str, int]]] = []
    for group in requirements:
        if not isinstance(group, list):
            return []
        choices: set[tuple[str, str, int]] = set()
        for req in group:
            if not isinstance(req, dict):
                continue
            kind, operator, value = req.get("type"), req.get("operator"), req.get("value")
            variable = req.get("variable")
            if kind not in ("DX", "IX", "JX", "GLB") or operator not in (50, 51):
                continue
            if kind == "IX" and req.get("object") != "player":
                continue
            if not isinstance(variable, str) or not variable or len(variable) > 96:
                continue
            if kind == "JX" and variable.lower() == quest_id.lower():
                continue  # the current quest's own stage is already known
            if not isinstance(value, (int, float)) or not math.isfinite(value) or value < 0:
                continue
            needed = math.floor(value) + 1 if operator == 50 else math.ceil(value)
            if 0 < needed <= 1000:
                choices.add((kind, clean(variable).lower(), needed))
        groups.append(choices)
    common = set.intersection(*groups)
    # The selected source's target stages have at most five shared measurable
    # conditions. Keep a hard bound for both the TSV and the handheld UI.
    return sorted(common, key=lambda c: ({"DX": 0, "IX": 1, "JX": 2, "GLB": 3}[c[0]], c[1], c[2]))[:5]


def convert(source: Path, output: Path) -> tuple[int, int]:
    info = yaml.safe_load((source / "info.yaml").read_text(encoding="utf-8"))
    if not isinstance(info, dict) or info.get("version") != 7:
        raise ValueError("expected Quest Markers Plus questData version 7")
    quests = yaml.safe_load((source / "quests.yaml").read_text(encoding="utf-8"))
    objects = yaml.safe_load((source / "questObjects.yaml").read_text(encoding="utf-8"))
    if not isinstance(quests, dict) or not isinstance(objects, dict):
        raise ValueError("quest tables must be mappings")

    by_stage: dict[tuple[str, int], list[tuple[int, str, str, int, int, int]]] = defaultdict(list)
    for object_id, record in objects.items():
        if not isinstance(record, dict):
            continue
        positions = record.get("positions") or []
        total = record.get("total", 0)
        # Common generic objects have hundreds of placements. They cannot
        # identify a useful quest destination, so leave those to manual pins.
        if not isinstance(positions, list) or not 0 < len(positions) <= 12:
            continue
        if not isinstance(total, (int, float)) or total > 12:
            continue
        targets = []
        for position in positions:
            if not isinstance(position, dict):
                continue
            coords = position.get("pos")
            if not isinstance(coords, list) or len(coords) < 3:
                continue
            if not all(isinstance(v, (int, float)) and math.isfinite(v) and abs(v) < 1e7 for v in coords[:3]):
                continue
            cell = clean(position.get("name") or "")
            targets.append((int(total), clean(object_id).lower(), cell,
                            round(coords[0]), round(coords[1]), round(coords[2])))
        if not targets:
            continue
        for stage in record.get("stages") or []:
            if not isinstance(stage, dict):
                continue
            quest_id, index = stage.get("id"), stage.get("index")
            if isinstance(quest_id, str) and isinstance(index, int):
                by_stage[(quest_id.lower(), index)].extend(targets)

    rows: list[tuple[object, ...]] = []
    for quest_id, stages in quests.items():
        if not isinstance(quest_id, str) or not isinstance(stages, dict):
            continue
        for current, data in stages.items():
            if not isinstance(current, str) or not current.isdecimal() or not isinstance(data, dict):
                continue
            # nextIndex is the likely route, while next lists other valid branches.
            # A primary route can have many placements, so take one rare target
            # per branch before taking more from any one route.
            next_stages = []
            for value in [data.get("nextIndex"), *(data.get("next") or [])]:
                if isinstance(value, int) and value not in next_stages:
                    next_stages.append(value)
            candidates = {stage: sorted(set(by_stage.get((quest_id.lower(), stage), [])))
                          for stage in next_stages}
            progress = {stage: shared_progress(stages.get(str(stage)), quest_id) for stage in next_stages}
            chosen = []
            seen_targets = set()
            while len(chosen) < 8 and any(candidates.values()):
                for stage in next_stages:
                    if candidates[stage]:
                        target = candidates[stage].pop(0)
                        if target[1:] in seen_targets:
                            continue
                        seen_targets.add(target[1:])
                        chosen.append((stage, target))
                        if len(chosen) == 8:
                            break
            for next_stage, (_, target_id, cell, x, y, z) in chosen:
                conditions = progress[next_stage]
                rows.append((quest_id.lower(), int(current), next_stage, target_id, cell, x, y, z,
                             *(part for condition in conditions for part in condition)))
    rows.sort()

    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", newline="\n", dir=output.parent,
                                     prefix="quest-targets-", suffix=".tmp", delete=False) as stream:
        temp = Path(stream.name)
        stream.write("# MW3DS quest targets v3; quest\tcurrent stage\tnext stage\tobject\tcell\tx\ty\tz\tcondition triples...\n")
        for row in rows:
            stream.write("\t".join(map(clean, row)) + "\n")
    os.replace(temp, output)
    return len(rows), len({row[0] for row in rows})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--quest-data", type=Path, required=True,
                        help="Quest Markers Plus Data Files/questData directory")
    parser.add_argument("--out", type=Path, required=True,
                        help="destination quest-targets.tsv in an MW3DS data pack")
    args = parser.parse_args()
    count, quests = convert(args.quest_data, args.out)
    print(f"Wrote {count} target hints for {quests} quests to {args.out}")
