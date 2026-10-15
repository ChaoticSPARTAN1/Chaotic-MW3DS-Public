"""Shortest interior exit routes from converted door references."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from exit_routes import build_exit_routes  # noqa: E402


def room(name, *doors):
    return {"name": name, "file": name.lower() + ".cel", "interior": True, "refs": list(doors)}


def door(name, target, x=0):
    return {"id": name, "pos": (x, 0, 0),
            "dest": {"cell": target or None, "pos": (0, 0, 0), "rot": (0, 0, 0)}}


class ExitRouteTests(unittest.TestCase):
    def test_direct_exit_and_two_room_path(self):
        cells = [room("Hall", door("toLobby", "Lobby")),
                 room("Lobby", door("toOutside", "Town")),
                 {"name": "Town", "file": "town.cel", "interior": False,
                  "grid": [0, 0], "refs": []}]
        routes = build_exit_routes(cells)
        self.assertEqual(routes["hall.cel"][0]["hops"], 2)
        self.assertEqual(routes["hall.cel"][0]["path"], ["Hall", "Lobby", "Town"])
        self.assertEqual(routes["lobby.cel"][0]["hops"], 1)

    def test_only_shortest_first_doors_survive(self):
        cells = [room("A", door("near", "B", 1), door("far", "C", 9)),
                 room("B", door("outside", "Town")),
                 room("C", door("next", "D")),
                 room("D", door("outside2", "Town")),
                 {"name": "Town", "file": "town.cel", "interior": False,
                  "grid": [0, 0], "refs": []}]
        self.assertEqual([r["door"] for r in build_exit_routes(cells)["a.cel"]], ["near"])

    def test_unresolved_cycle_is_not_an_exit(self):
        cells = [room("A", door("ab", "B")), room("B", door("ba", "A"))]
        self.assertEqual(build_exit_routes(cells), {})

    def test_unnamed_exterior_destination_uses_grid(self):
        cells = [room("Shed", door("out", "")),
                 {"name": "Seyda Neen", "file": "outside.cel", "interior": False,
                  "grid": [0, 0], "refs": []}]
        self.assertEqual(build_exit_routes(cells)["shed.cel"][0]["exit"], "Seyda Neen")


if __name__ == "__main__":
    unittest.main()
