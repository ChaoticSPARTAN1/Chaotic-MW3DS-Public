"""Adjacent modular LAND changes reconstruct both map zoom levels exactly."""
import io
import os
import json
import subprocess
import sys
from pathlib import Path
import tempfile

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
import worldmap
from terrain import Terrain, VERTS

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def land(colour):
    delta = np.zeros((VERTS, VERTS), dtype=np.int8)
    return {"VHGT": np.float32(100).tobytes() + delta.tobytes(),
            "VCLR": np.tile(np.array(colour, dtype=np.uint8), (VERTS * VERTS, 1)).tobytes()}


class Archive:
    def __init__(self):
        stream = io.BytesIO()
        Image.new("RGB", (4, 4), (200, 160, 110)).save(stream, format="PNG")
        self.data = stream.getvalue()

    def exists(self, _):
        return True

    def read(self, _):
        return self.data


def check(size):
    center = size // 2
    db = {"LAND": {(x, y): land((255, 255, 255)) for y in range(size) for x in range(size)},
          "LTEX": {}}
    changed = {(center, center): land((255, 45, 45)),
               (center + 1, center): land((40, 220, 80))}
    base_terrain = Terrain(db, 0, 0, size - 1, size - 1)
    full_terrain = Terrain(db, 0, 0, size - 1, size - 1, changed)
    arch = Archive()
    profiles = []
    for gy in range(center - 1, center + 2):
        for gx in range(center - 1, center + 3):
            profiles.append((gx, gy, 1, [f"{center},{center}"], [], (0,),
                             changed, {}))
    captured = {}
    original_encoder = worldmap.encode_image
    worldmap.encode_image = lambda image, path, _: captured.setdefault(Path(path).name, image.copy())
    try:
        patches = worldmap.build_variant_patches(db, arch, base_terrain, profiles)
    finally:
        worldmap.encode_image = original_encoder
    baseline = worldmap.map_images(worldmap.map_colours(db, arch, base_terrain))
    target = worldmap.map_images(worldmap.map_colours(db, arch, full_terrain))
    for kind, index in (("base", 0), ("detail", 2)):
        if kind == "detail" and baseline[2] is None:
            continue
        first = baseline[index][0] if kind == "detail" else baseline[index]
        expected = target[index][0] if kind == "detail" else target[index]
        actual = first.copy()
        for row in patches:
            if kind not in row:
                continue
            p = row[kind]
            actual.paste(captured[p["file"]].crop((0, 0, p["w"], p["h"])), (p["x"], p["y"]))
        assert np.array_equal(np.asarray(actual), np.asarray(expected)), (size, kind)
    assert patches, "test changes produced no map patches"


def runtime_check():
    with tempfile.TemporaryDirectory(prefix="mw3ds-map-variants-") as temp:
        data = Path(temp)
        variants = []
        for a, b, name in ((1, 0, "both"), (0, 0, "land_off"),
                           (1, -1, "texture_off"), (0, -1, "both_off")):
            variants.append({"cell": "0,0", "neighbors": ["0,0"], "textures": ["7"],
                             "versions": [a, b],
                             "base": {"file": name + ".t3x", "x": 0, "y": 0,
                                      "w": 32, "h": 32, "tex_width": 32, "tex_height": 32}})
        (data / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False,
            "cells": [{"name": "Test", "file": "ext_0_0", "interior": False, "grid": [0, 0]}],
            "map": {"file": "map.t3x", "origin": [0, 0], "units_per_pixel": 128,
                    "width": 65, "height": 65, "tex_width": 128, "tex_height": 128,
                    "labels": []},
        }), encoding="utf-8")
        (data / "game_map_variants_0.json").write_text(json.dumps({
            "map_variants": variants}), encoding="utf-8")
        (data / "game_land_variants_0.json").write_text(json.dumps({
            "land_variants": [{"id": "0,0", "sources": ["", "a"]}]}), encoding="utf-8")
        (data / "game_ltex_variants_0.json").write_text(json.dumps({
            "ltex_variants": [{"id": "7", "sources": ["b"]}]}), encoding="utf-8")
        for disabled, expected in (((), "both"), (("a",), "land_off"),
                                   (("b",), "texture_off"), (("a", "b"), "both_off")):
            env = os.environ.copy()
            env["MW3DS_DIALOGUE_FIXTURE"] = (data / "game.json").as_posix()
            env["MW3DS_DISABLED_ESP_IDS"] = ",".join(disabled)
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 0, result.stdout + result.stderr
            got = [line.split("\t") for line in result.stdout.splitlines()
                   if line.startswith("MAPPATCH\t")]
            assert got == [["MAPPATCH", "0,0", expected + ".t3x", ""]], (disabled, got)


if __name__ == "__main__":
    runtime_check()
    check(5)
    check(17)   # 1089 source pixels force a 2x detail map and Lanczos base map
    if stage := os.getenv("MW3DS_MAP_REAL_STAGE"):
        os.environ["MW3DS_MORROWIND_DIR"] = stage
        from mwfiles import Archives, load_db
        db, arch = load_db(), Archives()
        xy = (-7, -10)  # Firemoth LAND height override in the selected private stage
        chain = db["land_variants"][xy]
        assert len(chain) >= 2
        terrain = Terrain(db, xy[0] - 1, xy[1] - 1, xy[0] + 1, xy[1] + 1)
        prior = {xy: chain[-2][1]}
        with tempfile.TemporaryDirectory(prefix="mw3ds-map-real-") as temp:
            old_out = worldmap.OUT
            worldmap.OUT = Path(temp)
            try:
                patches = worldmap.build_variant_patches(
                    db, arch, terrain, [(xy[0], xy[1], 1, [f"{xy[0]},{xy[1]}"], [], (0,), prior, {})])
            finally:
                worldmap.OUT = old_out
            sizes = [(row[layer]["file"], (Path(temp) / row[layer]["file"]).stat().st_size)
                     for row in patches for layer in ("base", "detail") if layer in row]
            assert all(size > 0 for _, size in sizes), sizes
        assert patches and patches[0].get("base"), "real Firemoth LAND override did not change the map"
        print(f"real Firemoth map patch: {patches[0]['base']['w']} x {patches[0]['base']['h']} px")
    print("adjacent modular LAND map overlays PASS")
