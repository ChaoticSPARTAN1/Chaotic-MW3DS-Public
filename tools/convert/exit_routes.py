"""Find the shortest door routes from each interior to an exterior cell.

The converter has all placed door references at once; the handheld does not.
Store only the first doors on shortest routes, so a 3DS exit hint can work in
interiors whose neighboring cells have not been streamed into memory.
"""

from collections import deque
from math import floor


def build_exit_routes(cells):
    by_name = {}
    exterior_grid = {}
    for index, cell in enumerate(cells):
        by_name.setdefault(cell["name"].casefold(), []).append(index)
        if not cell["interior"] and "grid" in cell:
            exterior_grid[tuple(cell["grid"])] = index

    doors = [[] for _ in cells]
    reverse = [[] for _ in cells]
    distance = [None] * len(cells)
    queue = deque()
    for index, cell in enumerate(cells):
        if not cell["interior"]:
            continue
        for ref in cell["refs"]:
            if "dest" not in ref or "pos" not in ref:
                continue
            dest = ref["dest"]
            destination = (dest.get("cell") or "").casefold()
            candidates = by_name.get(destination, []) if destination else []
            target = candidates[0] if candidates else None
            if destination and target is None:
                continue  # a missing content master must not appear to be an exit
            if target is None:
                pos = dest["pos"]
                grid = (floor(pos[0] / 8192), floor(pos[1] / 8192))
                target = exterior_grid.get(grid)
            outside = target is None or not cells[target]["interior"]
            if outside:
                name = cells[target]["name"] if target is not None else dest.get("cell") or "Outside"
                if not name:
                    name = "Outside"
                doors[index].append((ref, None, name))
                if distance[index] is None:
                    distance[index] = 1
                    queue.append(index)
            else:
                doors[index].append((ref, target, ""))
                reverse[target].append(index)

    while queue:
        target = queue.popleft()
        for source in reverse[target]:
            if distance[source] is None:
                distance[source] = distance[target] + 1
                queue.append(source)

    def best_path(index):
        for _, target, name in doors[index]:
            if target is None and distance[index] == 1:
                return [cells[index]["name"], name]
            if target is not None and distance[target] is not None and distance[target] == distance[index] - 1:
                rest = best_path(target)
                if rest:
                    return [cells[index]["name"], *rest]
        return []

    result = {}
    for index, cell in enumerate(cells):
        if not cell["interior"] or distance[index] is None:
            continue
        entries = []
        for ref, target, name in doors[index]:
            if target is None and distance[index] == 1:
                path = [cell["name"], name]
            elif target is not None and distance[target] is not None and distance[target] == distance[index] - 1:
                path = [cell["name"], *best_path(target)]
            else:
                continue
            if not path:
                continue
            entries.append({"door": ref["id"], "pos": list(ref["pos"]), "hops": distance[index],
                            "exit": path[-1], "path": path})
        if entries:
            result[cell["file"]] = entries
    return result
