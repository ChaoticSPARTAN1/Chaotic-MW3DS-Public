"""Distant landmarks follow CELL and object histories across ESP reloads."""

import base64
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch
import zlib

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "convert"))
from distant import static_record
from distant_static_variants import build_static_variants
from mwfiles import Record

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/native/mw3ds-native.exe"


def object_record(model):
    return Record("STAT", 0, [("NAME", b"tower\0"), ("MODL", model.encode() + b"\0")])


def placement():
    return [("FRMR", struct.pack("<I", 1)), ("NAME", b"tower\0"),
            ("DATA", struct.pack("<6f", 20, 20, 10, 0, 0, 0))]


def mesh(model):
    x = 2.0 if model == "core.nif" else 20.0
    return (np.array([[x, 0, 10], [x + 1, 0, 10], [x, 1, 10]], dtype=float),
            np.array([[1, 0, 0]] * 3, dtype=float),
            np.array([[0, 1, 2]], dtype=np.uint16))


def fake_statics(db, arch, sun_dir, sun, ambient, only_cells=None, refs_by_cell=None,
                 objects=None, model_cache=None, colour_cache=None):
    refs = refs_by_cell[(0, 0)]
    if not refs:
        return {}
    return {(0, 0): mesh(objects[refs[0]["id"].lower()].zstr("MODL"))}


def write_baseline(out, record):
    crc = zlib.crc32(record)
    (out / "distant_statics.bin").write_bytes(
        b"MWS2" + struct.pack("<II", 1, crc)
        + struct.pack("<iiIII", 0, 0, 32, len(record), 0) + record)
    samples = bytes(9 * 9 * 5)
    (out / "distant.bin").write_bytes(
        b"MWD1" + struct.pack("<iiIII", 0, 0, 1, 1, 8) + samples
        + b"STX2" + struct.pack("<II", 1, crc))


def run(out, disabled, xy="0,0"):
    env = os.environ.copy()
    env.update(MW3DS_DISTANT_FIXTURE=str(out), MW3DS_DISTANT_XY=xy,
               MW3DS_DISABLED_ESP_IDS=disabled)
    return subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)


def static_lines(result):
    return [tuple(map(int, line.split("\t")[1:])) for line in result.stdout.splitlines()
            if line.startswith("DISTANTSTATIC\t")]


def main():
    core, latest = object_record("core.nif"), object_record("new.nif")
    subs = placement()
    row = {"id": "g:0:0:00000001", "versions": [{
        "source": "b", "cell": [0, 0], "deleted": False,
        "subs": [[tag, base64.b64encode(data).decode()] for tag, data in subs],
    }]}
    db = {"CELL": {(0, 0): Record("CELL", 0, [("NAME", b"Test\0"), *subs])},
          "objects": {"tower": latest},
          "object_variants": {"tower": [("", core), ("a", latest)]}}
    with tempfile.TemporaryDirectory(prefix="mw3ds-distant-statics-") as temp:
        out = Path(temp)
        write_baseline(out, static_record((0, 0), mesh("new.nif")))
        with patch("distant_static_variants.distant_statics", fake_statics):
            rows = build_static_variants(db, None, None, None, None, [row], out)
        assert len(rows) == 1 and len(rows[0]["profiles"]) == 4, rows
        choices = {tuple(profile["versions"]): profile["file"] for profile in rows[0]["profiles"]}
        assert choices[(0, 1)] is None
        assert choices[(0, 0)] and (out / choices[(0, 0)]).is_file()
        assert choices[(-1, 1)] == choices[(-1, 0)] == ""
        (out / "game.json").write_text(json.dumps({
            "cell": "Test", "chargen": False,
            "cells": [{"name": "Test", "file": "ext_0_0", "interior": False, "grid": [0, 0]}],
        }), encoding="utf-8")
        (out / "game_reference_variants.json").write_text(json.dumps({
            "reference_variants": [{"id": row["id"], "sources": ["b"]}]}), encoding="utf-8")
        (out / "game_distant_static_variants.json").write_text(json.dumps({
            "distant_static_variants": rows}), encoding="utf-8")
        earlier = run(out, "a")
        assert earlier.returncode == 0, earlier.stdout + earlier.stderr
        assert static_lines(earlier) == [(0, 3, 3, 40), (1, 3, 3, 4), (2, 3, 3, 40)], static_lines(earlier)
        absent = run(out, "b")
        assert absent.returncode == 0, absent.stdout + absent.stderr
        assert static_lines(absent) == [(0, 3, 3, 40), (1, 0, 0, 0), (2, 3, 3, 40)], static_lines(absent)
        # Already converted packs keep the older reference/object schema.
        legacy = [{"id": "0,0", "references": [row['id']],
                   "objects": [{"id": "tower", "sources": ["", "a"]}], "profiles": rows[0]['profiles']}]
        (out / "game_distant_static_variants.json").write_text(json.dumps({"distant_static_variants": legacy}))
        assert static_lines(run(out, "a")) == static_lines(earlier)
        (out / "game_distant_static_variants.json").write_text(json.dumps({"distant_static_variants": rows}))
        file = out / choices[(0, 0)]
        file.rename(out / "hidden.bin")
        missing = run(out, "a")
        assert missing.returncode == 2, missing.stdout + missing.stderr
        (out / "hidden.bin").rename(file)
        content = file.read_bytes()
        file.write_bytes(b"bad")
        invalid = run(out, "a")
        assert invalid.returncode == 2, invalid.stdout + invalid.stderr
        file.write_bytes(content)
    moved_check()
    print("distant static source selection, removal, reload, and file guards PASS")


def moved_check():
    """A moved landmark belongs to its earlier cell when its moving ESP is off."""
    def block(gx):
        return [("FRMR", struct.pack("<I", 1)), ("NAME", b"tower\0"),
                ("DATA", struct.pack("<6f", gx * 8192 + 20, 20, 10, 0, 0, 0))]

    def version(source, gx):
        return {"source": source, "cell": [gx, 0], "deleted": False,
                "subs": [[tag, base64.b64encode(data).decode()] for tag, data in block(gx)]}

    def fake_moved(db, arch, sun_dir, sun, ambient, only_cells=None, refs_by_cell=None,
                   objects=None, model_cache=None, colour_cache=None):
        xy = next(iter(only_cells))
        if not refs_by_cell[xy]:
            return {}
        p, c, t = mesh("new.nif")
        p = p.copy()
        p[:, 0] += xy[0] * 8192
        return {xy: (p, c, t)}

    db = {"CELL": {(0, 0): Record("CELL", 0, [("NAME", b"Source\0")]),
                   (1, 0): Record("CELL", 0, [("NAME", b"Destination\0"), *block(1)])},
          "objects": {"tower": object_record("new.nif")}, "object_variants": {}}
    row = {"id": "g:0:0:00000001", "versions": [version("", 0), version("a", 1)]}
    with tempfile.TemporaryDirectory(prefix="mw3ds-distant-move-") as temp:
        out = Path(temp)
        record = static_record((1, 0), fake_moved(None, None, None, None, None,
                                                   only_cells={(1, 0)}, refs_by_cell={(1, 0): [1]})[(1, 0)])
        crc = zlib.crc32(record)
        (out / "distant_statics.bin").write_bytes(
            b"MWS2" + struct.pack("<II", 1, crc)
            + struct.pack("<iiIII", 1, 0, 32, len(record), 0) + record)
        with patch("distant_static_variants.distant_statics", fake_moved):
            rows = build_static_variants(db, None, None, None, None, [row], out)
        chosen = {entry["id"]: {tuple(p["versions"]): p["file"] for p in entry["profiles"]}
                  for entry in rows}
        assert chosen["0,0"][(1,)] is None
        assert chosen["0,0"][(0,)] and (out / chosen["0,0"][(0,)]).is_file()
        assert chosen["1,0"][(1,)] is None
        assert chosen["1,0"][(0,)] == ""


if __name__ == "__main__":
    main()
