"""LAND alternatives must preserve the converter's stitched border rules."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from terrain import Terrain, VERTS, ltex_path


def land(height, texture):
    delta = np.zeros((VERTS, VERTS), dtype=np.int8)
    return {"VHGT": np.float32(height / 8).tobytes() + delta.tobytes(),
            "VTEX": np.full(256, texture, dtype="<u2").tobytes()}


def main():
    class Archive:
        @staticmethod
        def exists(_):
            return False

    assert ltex_path({"LTEX": {7: "latest.tga"}}, Archive(), 8) == "textures\\latest.dds"
    assert ltex_path({"LTEX": {7: "latest.tga"}}, Archive(), 8,
                     {7: "earlier.tga"}) == "textures\\earlier.dds"
    assert ltex_path({"LTEX": {7: "latest.tga"}}, Archive(), 8,
                     {7: None}) == "textures\\_land_default.dds"
    records = {(x, y): land(x * 8 + y * 16, x + 4) for y in range(4) for x in range(4)}
    db = {"LAND": records}
    terrain = Terrain(db, 0, 0, 3, 3)
    earlier = land(-160, 22)
    alternate = terrain.with_land(1, 1, earlier, db)
    rebuilt = Terrain(db, 0, 0, 3, 3, {(1, 1): earlier})
    assert alternate.cell_fingerprint(1, 1) == rebuilt.cell_fingerprint(1, 1)
    assert alternate.cell_fingerprint(1, 1) != terrain.cell_fingerprint(1, 1)
    assert np.array_equal(alternate.collision(1, 1, 1, 1)[0], rebuilt.collision(1, 1, 1, 1)[0])
    assert alternate.has_land[1 - alternate.y0, 1 - alternate.x0]
    absent = terrain.with_land(1, 1, None, db)
    assert not absent.has_land[1 - absent.y0, 1 - absent.x0]
    assert absent.cell_fingerprint(1, 1) == Terrain(db, 0, 0, 3, 3, {(1, 1): None}).cell_fingerprint(1, 1)
    # An unchanged cell still needs a different mesh when its eastern neighbor changes.
    neighbor_record = land(320, 19)
    neighbor = terrain.with_records(1, 1, db, {(2, 1): neighbor_record})
    full_neighbor = Terrain(db, 0, 0, 3, 3, {(2, 1): neighbor_record})
    assert neighbor.cell_fingerprint(1, 1) == full_neighbor.cell_fingerprint(1, 1)
    assert neighbor.cell_fingerprint(1, 1) != terrain.cell_fingerprint(1, 1)
    east = terrain.with_records(2, 1, db, {(2, 1): neighbor_record})
    assert np.array_equal(neighbor.h[64:129, 128], east.h[64:129, 64])
    print("LAND local alternatives and stitched borders PASS")


if __name__ == "__main__":
    main()
