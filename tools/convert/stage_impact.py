"""Convert a selected Impact Effects sound pack for MW3DS's private SD data.

The OpenMW Lua mod itself is staged separately. These sounds are only used by
MW3DS's native impact path; no third-party audio is checked into the repository.
"""

from __future__ import annotations

import argparse
import io
import json
import os
import re
import struct
import zlib
from pathlib import Path

from PIL import Image

from audio_media import convert_sound, flush_audio_caches
from mwfiles import Archives


RATE = 22050


def _unpack(path: Path) -> dict:
    data = path.read_bytes()
    if data[:4] == b"MWZ1":
        expected = struct.unpack_from("<I", data, 4)[0]
        data = zlib.decompress(data[8:])
        if len(data) != expected:
            raise ValueError(f"Damaged converted game section: {path}")
    return json.loads(data)


def _pack(path: Path, data: dict) -> None:
    raw = json.dumps(data, separators=(",", ":")).encode("utf-8")
    path.write_bytes(b"MWZ1" + struct.pack("<I", len(raw)) + zlib.compress(raw, 9))


def write_visuals(output: Path, visuals: dict, previous_part: int | None) -> int | None:
    """Reuse only a part we own; a new level conversion can reuse its old number."""
    parts = sorted(output.glob("game_firstperson_*.json"))
    used = {int(m.group(1)) for p in parts if (m := re.fullmatch(r"game_firstperson_(\d+)\.json", p.name))}
    if used:
        previous = output / f"game_firstperson_{previous_part}.json"
        owned = previous_part in used and _unpack(previous).get('impact_effects_vfx') == 1
        part = previous_part if owned else max(used) + 1
        _pack(output / f"game_firstperson_{part}.json",
              {"impact_effects_vfx": 1, "firstperson": {"vfx": visuals}})
        return part
    single = output / "game_firstperson.json"
    if single.is_file():
        data = _unpack(single)
        data["firstperson"].setdefault("vfx", {}).update(visuals)
        _pack(single, data)
    return None


def stage_visuals(data_files: Path, output: Path, game_dir: Path | None, previous_part: int | None) -> int | None:
    # The selected private mod includes these meshes. Build only the pieces it actually provides.
    # FirstPerson.write() would replace the whole fp folder, so write the new pieces individually.
    if not (data_files / "Meshes" / "e" / "impact").is_dir():
        return None
    if game_dir:
        os.environ["MW3DS_MORROWIND_DIR"] = str(game_dir)
    os.environ["MW3DS_OVERLAY_DIRS"] = str(data_files)
    from firstperson import FirstPerson, write_piece
    from mwfiles import Archives
    from textures import TextureSet, encode_one, tex3ds_path, texture_out_name

    # mwfiles is imported before command-line arguments are parsed. Pass these
    # explicitly so a fresh invocation does not silently omit the selected mod.
    archive = Archives(data_files=game_dir / "Data Files" if game_dir else None,
                       overlays=[data_files])
    textures = TextureSet(archive)
    fp = FirstPerson({"objects": {}}, archive, textures, output / "fp")
    models = {"impact_dust": "cloudSmall.nif", "impact_snow": "cloudLarge.nif",
              "impact_metal": "metalSpark.nif", "impact_parry": "parrySpark.nif",
              "impact_water": "waterSplash.nif"}
    visuals = {}
    for key, file in models.items():
        path = "e/impact/" + file
        if not archive.exists("meshes/" + path):
            continue
        piece = fp.vfx_model(path)
        if not piece:
            continue
        target = output / "fp" / (piece + ".fpm")
        target.parent.mkdir(parents=True, exist_ok=True)
        write_piece(target, fp.pieces[piece])
        raw = target.read_bytes()
        target.write_bytes(b"MWZ1" + struct.pack("<I", len(raw)) + zlib.compress(raw, 9))
        visuals[key] = piece

    for source, request in textures.req.items():
        name = texture_out_name(source)
        target = output / "tex" / f"{zlib.crc32(name.encode('latin-1')) & 63:02x}" / name
        if target.is_file():
            continue
        image = Image.open(io.BytesIO(archive.read(source))).convert("RGBA")
        target.parent.mkdir(parents=True, exist_ok=True)
        encode_one(tex3ds_path(), image, target, textures.limit(request["px"]), request["alpha"])

    if not visuals:
        return None
    return write_visuals(output, visuals, previous_part)


def stage(data_files: Path, output: Path, game_dir: Path | None = None) -> dict[str, list[str]]:
    source = data_files / "Sound" / "Fx" / "impact"
    if not source.is_dir():
        raise ValueError(f"Impact Effects sounds missing: {source}")
    groups: dict[str, list[str]] = {}
    archive = Archives(bsa_names=(), data_files=data_files, overlays=[])
    for folder in sorted(source.iterdir(), key=lambda p: p.name.casefold()):
        if not folder.is_dir():
            continue
        names = []
        for number, file in enumerate(sorted(folder.glob("*.wav"), key=lambda p: p.name.casefold()), 1):
            if number > 99:
                raise ValueError(f"Too many impact sounds in {folder}")
            name = f"impact_{folder.name.casefold()}_{number:02d}.snd"
            selected = convert_sound(archive, str(file.relative_to(data_files)), output / 'snd',
                                     rate=RATE, shard=True, filename=name)
            if selected is None:
                raise ValueError(f'Could not convert Impact Effects sound: {file}')
            names.append(name)
        if names:
            groups[folder.name.casefold()] = names
    if not groups:
        raise ValueError(f"No Impact Effects WAVs found in {source}")
    flush_audio_caches()
    marker = output / "impact-effects.json"
    prior = json.loads(marker.read_text(encoding="utf-8")) if marker.is_file() else {}
    part = stage_visuals(data_files, output, game_dir, prior.get("vfxPart"))
    metadata = {"version": 1, "sounds": groups}
    if part is not None:
        metadata["vfxPart"] = part
    marker.write_text(json.dumps(metadata, separators=(",", ":")), encoding="utf-8")
    return groups


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-files", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--game-dir", type=Path)
    args = parser.parse_args()
    groups = stage(args.data_files.resolve(), args.out.resolve(), args.game_dir.resolve() if args.game_dir else None)
    print(f"Staged {sum(map(len, groups.values()))} private Impact Effects sounds in {len(groups)} groups")


if __name__ == "__main__":
    main()
