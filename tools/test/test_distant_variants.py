"""Sparse distant LAND/LTEX patches must match a complete distant-grid rebuild."""

import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from distant import (DISTANT_STEP, SEA_MARGIN, build_distant, distant_cell_samples,
                     write_distant_variants)
from terrain import Terrain, VERTS

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def land(height, texture):
    delta = np.zeros((VERTS, VERTS), dtype=np.int8)
    return {"VHGT": np.float32(height / 8).tobytes() + delta.tobytes(),
            "VTEX": np.full(256, texture, dtype="<u2").tobytes()}


class Archive:
    def __init__(self):
        self.images = {}
        for name, colour in (("latest", (230, 50, 40)), ("earlier", (30, 180, 80)),
                             ("_land_default", (90, 90, 90))):
            data = io.BytesIO()
            Image.new("RGB", (4, 4), colour).save(data, format="PNG")
            self.images[f"textures\\{name}.dds"] = data.getvalue()

    def exists(self, name):
        return name.lower() in self.images

    def read(self, name):
        return self.images[name.lower()]


def grid_cell(path, terrain, gx, gy):
    raw = path.read_bytes()
    assert raw[:4] == b"MWD1"
    x0, y0, nx, ny, per = struct.unpack_from("<iiIII", raw, 4)
    assert (x0, y0, nx, ny) == (terrain.x0 - SEA_MARGIN, terrain.y0 - SEA_MARGIN,
                                terrain.nx + 2 * SEA_MARGIN, terrain.ny + 2 * SEA_MARGIN)
    cols = nx * per + 1
    x = (gx - x0) * per
    y = (gy - y0) * per
    return b"".join(raw[24 + ((y + j) * cols + x) * 5:24 + ((y + j) * cols + x + per + 1) * 5]
                    for j in range(per + 1))


def real_stage_check(stage):
    """Optional private staged ESP evidence, with no game bytes saved in the repository."""
    os.environ["MW3DS_MORROWIND_DIR"] = str(stage)
    from mwfiles import Archives, load_db

    db, arch = load_db(), Archives()
    xy = (-7, -10)
    chain = db["land_variants"][xy]
    assert len(chain) >= 2 and chain[-1][0]
    source = chain[-1][0]
    terrain = Terrain(db, xy[0] - 1, xy[1] - 1, xy[0] + 1, xy[1] + 1)
    previous = terrain.with_records(*xy, db, {xy: chain[-2][1]})
    sun_dir = np.array([0.0, 0.0, 1.0])
    sun, ambient = np.array([0.4, 0.4, 0.4]), np.array([0.3, 0.3, 0.3])
    base = distant_cell_samples(db, arch, terrain, *xy, sun_dir, sun, ambient)
    prior = distant_cell_samples(db, arch, previous, *xy, sun_dir, sun, ambient)
    changed = next((i for i in range(81) if base[i * 5:i * 5 + 5] != prior[i * 5:i * 5 + 5]), None)
    assert changed is not None, "Selected real LAND override has no distant sample difference"
    with tempfile.TemporaryDirectory(prefix="mw3ds-distant-real-") as temp:
        out = Path(temp)
        build_distant(db, arch, terrain, sun_dir, sun, ambient, out / "distant.bin", statics=False)
        assert base == grid_cell(out / "distant.bin", terrain, *xy)
        write_distant_variants(out / "distant_variants.bin", terrain,
                               {xy: {"base": base, "files": {"ext_probe_land_p1": prior}}})
        ident = f"{xy[0]},{xy[1]}"
        (out / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "distant_variants": True,
            "cells": [{"name": "Test", "file": "ext_probe", "interior": False, "grid": list(xy)}],
        }), encoding="utf-8")
        (out / "game_land_variants.json").write_text(json.dumps({
            "land_variants": [{"id": ident, "sources": [item[0] for item in chain]}],
        }), encoding="utf-8")
        (out / "game_land_geometry.json").write_text(json.dumps({
            "land_geometry": [{"id": ident, "neighbors": [ident], "textures": [], "profiles": [
                {"versions": [len(chain) - 1], "file": "ext_probe"},
                {"versions": [len(chain) - 2], "file": "ext_probe_land_p1"},
            ]}],
        }), encoding="utf-8")
        env = os.environ.copy()
        env.update(MW3DS_DISTANT_FIXTURE=str(out), MW3DS_DISTANT_XY=ident,
                   MW3DS_DISTANT_SAMPLE=f"{changed % 9},{changed // 9}", MW3DS_DISABLED_ESP_IDS=source)
        result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, result.stdout + result.stderr
        actual = [tuple(map(int, line.split("\t")[1:6])) for line in result.stdout.splitlines()
                  if line.startswith("DISTANT\t")]
        def expected(samples):
            return struct.unpack_from("<hBBB", samples, changed * 5)
        assert actual == [(0, *expected(base)), (1, *expected(prior)),
                          (2, *expected(base))], actual
    print(f"Real staged LAND {ident}: {sum(base[i:i + 5] != prior[i:i + 5] for i in range(0, 405, 5))} "
          "distant samples changed and restored")


def main():
    db = {"LAND": {(x, y): land(128 + x * 20, 1) for y in range(3) for x in range(3)},
          "LTEX": {0: "latest.tga"}}
    arch = Archive()
    sun_dir = np.array([0.0, 0.0, 1.0])
    sun, ambient = np.array([0.4, 0.4, 0.4]), np.array([0.3, 0.3, 0.3])
    latest = Terrain(db, 0, 0, 2, 2)
    overrides = {(1, 1): land(416, 1)}
    previous = latest.with_records(1, 1, db, overrides)
    full_previous = Terrain(db, 0, 0, 2, 2, overrides)
    with tempfile.TemporaryDirectory(prefix="mw3ds-distant-") as temp:
        out = Path(temp)
        for name, terrain in (("latest", latest), ("previous", full_previous)):
            build_distant(db, arch, terrain, sun_dir, sun, ambient, out / f"{name}.bin", statics=False)
        base = distant_cell_samples(db, arch, latest, 1, 1, sun_dir, sun, ambient)
        prior = distant_cell_samples(db, arch, previous, 1, 1, sun_dir, sun, ambient)
        assert base == grid_cell(out / "latest.bin", latest, 1, 1)
        assert prior == grid_cell(out / "previous.bin", full_previous, 1, 1)
        assert prior != base
        texture_only = distant_cell_samples(db, arch, latest, 1, 1, sun_dir, sun, ambient,
                                            ltex_overrides={0: "earlier.tga"})
        assert texture_only != base
        # The eastern cell sees the changed shared vertex on its western edge.
        east = distant_cell_samples(db, arch, latest.with_records(2, 1, db, overrides), 2, 1,
                                    sun_dir, sun, ambient)
        per = (VERTS - 1) // DISTANT_STEP
        for j in range(per + 1):
            assert prior[(j * (per + 1) + per) * 5:(j * (per + 1) + per + 1) * 5] == \
                   east[j * (per + 1) * 5:(j * (per + 1) + 1) * 5]
        path = out / "distant_variants.bin"
        write_distant_variants(path, latest, {(1, 1): {"base": base,
                                                       "files": {"ext_1_1_land_p1": prior,
                                                                 "ext_1_1_land_p2": texture_only}}})
        raw = path.read_bytes()
        assert struct.unpack_from("<4sIiiIIII", raw) == (b"MWDV", 1, 0, 0, 3, 3, 8, 1)
        assert raw[44:44 + len(base)] == base
        (out / "distant.bin").write_bytes((out / "latest.bin").read_bytes())
        (out / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False, "distant_variants": True,
            "cells": [{"name": "Test", "file": "ext_1_1", "interior": False, "grid": [1, 1]}],
        }), encoding="utf-8")
        (out / "game_land_variants.json").write_text(json.dumps({
            "land_variants": [{"id": "1,1", "sources": ["", "a"]}],
        }), encoding="utf-8")
        (out / "game_land_geometry.json").write_text(json.dumps({
            "land_geometry": [{"id": "1,1", "neighbors": ["1,1"], "textures": [], "profiles": [
                {"versions": [1], "file": "ext_1_1"},
                {"versions": [0], "file": "ext_1_1_land_p1"},
            ]}],
        }), encoding="utf-8")
        env = os.environ.copy()
        env.update(MW3DS_DISTANT_FIXTURE=str(out), MW3DS_DISTANT_XY="1,1",
                   MW3DS_DISABLED_ESP_IDS="a")
        result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, result.stdout + result.stderr
        reported = [tuple(map(int, line.split("\t")[1:6])) for line in result.stdout.splitlines()
                    if line.startswith("DISTANT\t")]
        def center(samples):
            at = (4 * 9 + 4) * 5
            h, r, g, b = struct.unpack_from("<hBBB", samples, at)
            return h, r, g, b
        assert reported == [(0, *center(base)), (1, *center(prior)), (2, *center(base))], reported
        path.write_bytes(raw[:44] + bytes([raw[44] ^ 1]) + raw[45:])
        stale = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert stale.returncode == 2, (stale.stdout, stale.stderr)
        path.unlink()
        missing = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
        assert missing.returncode == 2, (missing.stdout, missing.stderr)
    print("Distant LAND and LTEX samples match full grid rebuilds")
    if os.environ.get("MW3DS_DISTANT_REAL_STAGE"):
        real_stage_check(Path(os.environ["MW3DS_DISTANT_REAL_STAGE"]))


if __name__ == "__main__":
    main()
