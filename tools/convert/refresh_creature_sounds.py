"""Add SNDG creature sounds to an existing converted data directory.

This avoids reconverting meshes and cells when upgrading an older preview.
Fresh conversions get the same data through build_game.py.
"""
import argparse
import json
import struct
import zlib
from pathlib import Path

from level import convert_sound
from audio_media import flush_audio_caches
from mwfiles import Archives, DATA_FILES, read_records
from creature_sounds import add_generator, resolve_creature_sounds


def read_json(path):
    data = path.read_bytes()
    return json.loads(zlib.decompress(data[8:]) if data.startswith(b"MWZ1") else data)


def write_json(path, value):
    data = json.dumps(value, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    packed = zlib.compress(data, 9)
    path.write_bytes(b"MWZ1" + struct.pack("<I", len(data)) + packed if len(packed) + 8 < len(data) else data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument('--plugin', type=Path, action='append', default=[], help='Additional source plugins in load order')
    args = parser.parse_args()
    data = args.data
    generators, definitions, objects = {}, {}, {}
    for path in [DATA_FILES / name for name in ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")] + args.plugin:
        if not path.exists():
            continue
        for rec in read_records(path, {"SNDG", "SOUN", "CREA"}):
            if rec.tag == "SNDG":
                add_generator(generators, rec)
            elif rec.tag == "SOUN":
                definitions[rec.id.lower()] = rec
            elif rec.tag == "CREA":
                objects[rec.id.lower()] = rec
    wanted = set()
    wanted.add('drown')
    creatures = 0
    for path in sorted(data.glob("game_actors_*.json")):
        section = read_json(path)
        for actor in section["actors"]:
            if not actor.get("creature"):
                continue
            rec = objects.get(actor['id'].lower())
            if rec is None:
                raise ValueError(f"Creature source record missing: {actor['id']}")
            actor["sounds"] = resolve_creature_sounds(rec, objects, generators)
            wanted.update(filter(None, actor["sounds"]))
            creatures += 1
        write_json(path, section)
    game_path = data / "game.json"
    game = read_json(game_path)
    archive = Archives()
    converted = 0
    missing = []
    for sid in sorted(wanted):
        rec = definitions.get(sid)
        if rec is None or rec.get("DATA") is None:
            missing.append(sid)
            continue
        file = convert_sound(archive, "Sound\\" + rec.zstr("FNAM"), data / "snd", shard=True)
        if file is None:
            missing.append(sid)
            continue
        raw = rec.get("DATA")
        game["sounds"][sid] = {"file": file, "volume": raw[0] / 255.0, "min": raw[1], "max": raw[2]}
        converted += 1
    flush_audio_caches()
    write_json(game_path, game)
    print(f"creature audio: {creatures} actors, {converted} refreshed sounds, {len(missing)} missing: {missing[:12]}")


if __name__ == "__main__":
    main()
