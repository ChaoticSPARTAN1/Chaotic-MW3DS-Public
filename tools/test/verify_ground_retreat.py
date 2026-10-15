"""Verify physical progress in the real runtime's ground-retreat trace."""

import argparse
import math
from pathlib import Path
import re


NUMBER = r"(-?\d+(?:\.\d+)?)"
START = re.compile(r"combat: (.+) cannot reach the player; retreats over reachable ground to "
                   + NUMBER + " " + NUMBER + " " + NUMBER + r" \(ref (\d+)\)")
POSITION = re.compile(r"combat: (.+) ground retreat (?:at|leaves combat at) "
                      + NUMBER + " " + NUMBER + " " + NUMBER + r".*\(ref (\d+)\)")


def verify(path):
    episodes = []
    active = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        start = START.search(line)
        if start:
            actor, x, y, z, ref = start.groups()
            episode = {"actor": actor, "goal": (float(x), float(y)), "positions": []}
            episodes.append(episode)
            active[int(ref)] = episode
        position = POSITION.search(line)
        if position:
            actor, x, y, z, ref = position.groups()
            episode = active.get(int(ref))
            if episode and episode["actor"] == actor:
                episode["positions"].append((float(x), float(y)))
    moved = []
    for episode in episodes:
        positions = episode["positions"]
        if len(positions) < 2:
            continue
        initial = positions[0]
        gx, gy = (episode["goal"][k] - initial[k] for k in range(2))
        distance = math.hypot(gx, gy)
        if distance < 1:
            continue
        # Require actual coordinate progress toward the planned goal, rather
        # than a timer reset, a new goal, or a reported remaining distance.
        best = max(min((p[0]-initial[0])*gx/distance + (p[1]-initial[1])*gy/distance,
                       distance-math.dist(p, episode["goal"])) for p in positions[1:])
        if best >= 100:
            moved.append((episode["actor"], round(best, 1)))
    assert moved, f"No retreat has 100 units of verified movement toward its goal: {path}"
    return episodes, moved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    episodes, moved = verify(args.log)
    print(f"Ground retreat motion PASS: {len(moved)}/{len(episodes)} observed routes have >=100 units of physical progress: {moved}")


if __name__ == "__main__":
    main()
