"""Converts the level: Seyda Neen and Balmora with every interior, and all the land between
them. The game starts with character creation in the Census and Excise Office.

The exterior is written one grid cell (8192 units) at a time, cells/ext_<x>_<y>.*; the 3DS keeps
the 3 x 3 cells around the player loaded. The walkable land is the rectangle around the towns'
cells (plus --margin); one more ring is coarse terrain and water only.

  --towns Balmora             other towns (no character creation unless Seyda Neen is included;
                              the game then starts in front of a door of the first town)
  --interiors office / none   fewer interiors (faster conversion, less voice audio)

Writes into out/data/:
  cells/<cell>.cel        geometry, collision, actors, swing doors, sky (convert_cell.py);
                          interiors by name, exterior grid cells as ext_<x>_<y> (m = minus)
  cells/<cell>.act        animated NPCs
  cells/<cell>.json       reference table: ids, positions, bounds, hideable ranges, doors
  textures/*.t3x          sized for the 3DS screen (textures.py)
  game.json               objects, scripts, dialogue, journal, classes, races, ... (build_game.py)
  sound/*.snd, music/*.snd  22 kHz mono PCM16 ('SND1', u32 rate, u32 samples, samples)
"""
import argparse
import base64
import faulthandler
import zlib
import json
import math
import os
import re
import struct
import time
from pathlib import Path

import numpy as np

import build_game
from actors import write_skeletons
from animlayers import npc_skeletons
from atomic_output import write_bytes
from convert_cell import EXTERIOR_COLLISION_SPILLS, EXTERIOR_SUN_DIR, Converter, record_fingerprint
from distant import build_distant
from distant_static_variants import build_static_variants
from creature import resolve_leveled
from firstperson import FirstPerson
from firstperson_media import build_firstperson_media, build_firstperson_record_variants
from firstperson_bindings import build_firstperson_bindings, binding_pieces
from mwfiles import DATA_FILES, Archives, Record, cell_refs, load_db, read_records
from object_geometry import build_object_geometry, model_chains
from mesh_geometry import build_mesh_geometry, mesh_chains
from actor_dependencies import build_actor_dependencies, prepare_actor_dependencies, RecordInputs
from audio_media import SoundSet, convert_sound, flush_audio_caches, snd_name
from land_media import build_land_media, land_media_path
from terrain import CELL_SIZE
from terrain import Terrain, land_textures, ltex_path
from worldmap import build_map, town_labels
from place_names import build_place_names
from uiassets import build_ui
from presentation_media import build_presentation_media
from artassets import build_art
from movies import build_movies
from textures import OUT, TextureSet, migrate_flat, shard_dir

START_CELL = "Imperial Prison Ship"          # a new game wakes up here (script CharGen: PositionCell)
START_SPAWN = ((61.0, -135.0, 24.0), 340.0)  # CharGen's PositionCell 61, -135, 24, 340 (degrees)
OFFICE_CELL = "Seyda Neen, Census and Excise Office"
TOWN = "Seyda Neen"                       # the town with character creation
TOWNS = ["Seyda Neen", "Balmora"]         # default level: both towns and the land between them
EXTERIOR = (-2, -9)                       # where the office doors lead
ENTRY_DOOR = "chargen customs door"       # exterior door the player arrives through
END_DOORS = set()                         # doors that end the level (none: the town is open)
# Main quest, up to Caius Cosades' first orders: the dungeons they send the player to (interiors
# whose names start with these) and exterior cells the walkable land must reach (their entrances)
QUEST_INTERIORS = ["Arkngthand", "Andrano Ancestral Tomb"]
QUEST_CELLS = [(0, -2)]                   # Arkngthand's doors, east of Balmora
# Exploring and fighting (Morrowind's Music/Explore and Music/Battle; 22 kHz mono like the rest)
MUSIC = [f"Music/Explore/mx_explore_{k}.mp3" for k in range(1, 8)]
MUSIC_BATTLE = [f"Music/Battle/MW battle{k}.mp3" for k in (1, 2, 3, 5)] + [f"Music/Battle/MW battle {k}.mp3" for k in (4, 7, 8)]
RATE = 22050
VOICE_RATE = 16000          # speech has next to nothing above 8 kHz; the 3DS speakers roll off there too
# game.json sections written to game_<name>.json (source/game.cpp reads them one at a time)
SPLIT_SECTIONS = ["actors", "actor_variants", "objects", "object_variants", "reference_variants", "cell_header_variants", "land_variants", "ltex_variants", "land_geometry", "object_geometry", "mesh_geometry", "texture_variants", "map_variants", "distant_static_variants", "scripts", "script_variants", "dialogue", "dialogue_variants", "journal", "gmst", "gmst_variants", "global_variants", "classes", "class_variants", "races", "race_variants", "region_variants", "enchantment_variants",
                  "birthsigns", "birthsign_variants", "spells", "spell_variants", "magic_effect_variants", "skill_variants", "sound_variants", "leveled_item_variants", "leveled_creature_variants", "voices", "ref_cells", "exit_routes", "ui", "firstperson", "factions", "faction_variants"]
SPLIT_SECTIONS.append('actor_media')
SPLIT_SECTIONS.append('firstperson_media')
SPLIT_SECTIONS.append('firstperson_record_variants')
SPLIT_SECTIONS.append('land_media')
SPLIT_SECTIONS.append('presentation_media')
SPLIT_SECTIONS.append('audio_media')
SPLIT_SECTIONS.append('map_places')
SPLIT_SECTIONS.append('movie_media')
SPLIT_SECTIONS.append('firstperson_bindings')
ROOT = Path(__file__).resolve().parents[2]
PART_BYTES = 400 * 1024                   # game_<section>_<k>.json parts of big sections
LINEAR_BUDGET_MB = 24                     # of the 32 MB linear heap, leaving room for frame buffers and audio

# Morrowind.ini [Weather Clear] defaults, used when the ini is missing a value
WEATHER_DEFAULTS = {"Sky Day Color": "095,135,203", "Fog Day Color": "206,227,255",
                    "Ambient Day Color": "137,140,160", "Sun Day Color": "255,252,238",
                    "Cloud Texture": "Tx_Sky_Clear.tga"}


# What OpenMW's Weather class reads besides colours, with the values its built-in fallbacks (files/openmw.cfg) give
# when Morrowind.ini has none: the key written to game.json and the ini key
WEATHER_KEYS = [("delta", "Transition Delta"), ("wind", "Wind Speed"), ("glare", "Glare View"),
                ("rain_threshold", "Rain Threshold"), ("thunder_freq", "Thunder Frequency"),
                ("thunder_threshold", "Thunder Threshold"), ("flash_decrement", "Flash Decrement"),
                ("clouds_max", "Clouds Maximum Percent"), ("precip", "Using Precip")]
WEATHER_VALUES = {"Clear": (.015, .1, 1, 0, 0, 0, 0, 1, 0), "Cloudy": (.015, .2, 1, 0, 0, 0, 0, 1, 0),
                  "Foggy": (.015, 0, .25, 0, 0, 0, 0, 1, 0), "Overcast": (.015, .2, 0, 0, 0, 0, 0, 1, 0),
                  "Rain": (.015, .3, 0, .6, 0, 0, 0, .66, 1), "Thunderstorm": (.03, .5, 0, .6, .4, .6, 4, .66, 1),
                  "Ashstorm": (.035, .8, 0, 0, 0, 0, 0, 1, 0), "Blight": (.04, .9, 0, 0, 0, 0, 0, 1, 0),
                  "Snow": (.015, 0, 0, 0, 0, 0, 0, 1, 0), "Blizzard": (.03, .9, 0, 0, 0, 0, 0, 1, 0)}


# The weathers as regions list their chances (Morrowind.ini [Weather <name>] sections)
WEATHER_NAMES = ["Clear", "Cloudy", "Foggy", "Overcast", "Rain", "Thunderstorm", "Ashstorm", "Blight", "Snow", "Blizzard"]


def region_entry(rec):
    """Weather, sleep creature and ambience from one REGN version."""
    ambient = [[data[:32].split(b"\0", 1)[0].decode("latin-1").lower(), data[32]]
               for tag, data in rec.subs if tag == "SNAM" and len(data) >= 33]
    return {"name": rec.zstr("FNAM") or rec.id, "chances": list(rec.get("WEAT") or b""),
            "sleep": (rec.zstr("BNAM") or "").lower(), "ambient": ambient}


def validate_land_references(baseline, alternate, name):
    """Terrain batches may move model ranges; save identity and actor order may not."""
    def stable(refs):
        return [{key: value for key, value in ref.items() if key not in ("ranges", "col")}
                for ref in refs]
    if stable(baseline["refs"]) != stable(alternate["refs"]):
        raise ValueError(f"LAND variant changed reference identity or metadata in {name}")
    if [record.id.lower() for record in baseline["npcs"]] != [
            record.id.lower() for record in alternate["npcs"]]:
        raise ValueError(f"LAND variant changed actor order in {name}")


def ref_owners(cell, leveled=()):
    """Ownership of a CELL record's references, in cell_refs order (same filter): per reference a dict
    with "owner" (NPC id), "ofac" / "orank" (faction and least rank), "oglob" (a global that, when set,
    lets the player use it: rented beds)."""
    refs, cur = [], None
    for tag, d in cell.subs:
        if tag == "FRMR":
            cur = {"pos": False, "deleted": False, "own": {}}
            refs.append(cur)
        elif cur is None:
            continue
        elif tag == "DATA":
            cur["pos"] = True
        elif tag == "DELE":
            cur["deleted"] = True
        elif tag in ("ANAM", "BNAM", "CNAM"):
            key = {"ANAM": "owner", "BNAM": "oglob", "CNAM": "ofac"}[tag]
            cur["own"][key] = d.split(bytes(1), 1)[0].decode("latin-1").lower()
        elif tag == "INDX":
            cur["own"]["orank"] = struct.unpack("<i", d)[0]
        elif tag == "TNAM":
            cur["own"]["trap"] = d.split(bytes(1), 1)[0].decode("latin-1").lower()     # trap spell
        elif tag == "NAME":
            cur["name"] = d.split(bytes(1), 1)[0].decode("latin-1").lower()
    return [dict(r["own"], **({"lev": r["name"]} if leveled and r.get("name") in leveled else {}))
            for r in refs if r["pos"] and not r["deleted"]]


def pathgrid_entry(pg, grid=None):
    if not pg or not pg[0]:
        return None
    ox, oy = (grid[0] * CELL_SIZE, grid[1] * CELL_SIZE) if grid is not None else (0, 0)
    return {"points": [[x + ox, y + oy, z] for x, y, z in pg[0]],
            "edges": [list(edge) for edge in pg[1]]}


def compress_file(path):
    """Lossless: 'MWZ1', u32 original size, zlib stream (source/zfile.cpp inflates on load)."""
    data = path.read_bytes()
    if data[:4] == b"MWZ1":
        return
    packed = zlib.compress(data, 9)
    if len(packed) + 8 < len(data):
        write_bytes(path, b"MWZ1" + struct.pack("<I", len(data)) + packed)


def finite(x):
    """Some records hold garbage float bits (NaN / inf); JSON has no such values."""
    if isinstance(x, float):
        return x if x == x and abs(x) != float("inf") else 0.0
    if isinstance(x, dict):
        return {k: finite(v) for k, v in x.items()}
    if isinstance(x, list):
        return [finite(v) for v in x]
    return x


def read_ini():
    path = DATA_FILES.parent / "Morrowind.ini"
    return path.read_text(encoding="cp1252", errors="replace") if path.exists() else ""


def ini_section(ini, name):
    m = re.search(r"^\[%s\]\s*$(.*?)(?=^\[|\Z)" % re.escape(name), ini, re.M | re.S)
    if not m:
        return {}
    return {k.strip(): v.strip() for k, v in (line.split("=", 1) for line in m.group(1).splitlines() if "=" in line)}


def ini_float(kv, key, default):
    """A number from an ini section; a trailing ';' comment and a missing value are tolerated."""
    try:
        return float(kv.get(key, "").split(";")[0].strip())
    except ValueError:
        return default


def class_quiz(ini):
    """The class questions live in Morrowind.ini ([Question 1] .. [Question 10])."""
    quiz = []
    for n in range(1, 11):
        kv = ini_section(ini, f"Question {n}")
        if not kv:
            continue
        quiz.append({"question": kv.get("Question", ""),
                     "answers": [kv.get(k, "") for k in ("AnswerOne", "AnswerTwo", "AnswerThree")],
                     "sound": kv.get("Sound", "")})
    return quiz


def weather(ini, name):
    kv = dict(WEATHER_DEFAULTS, **ini_section(ini, f"Weather {name}"))
    rgb = lambda key: np.array([int(c) for c in kv[key].split(",")[:3]], dtype=float) / 255.0
    return {"sky": rgb("Sky Day Color"), "fog": rgb("Fog Day Color"), "ambient": rgb("Ambient Day Color"),
            "sun": rgb("Sun Day Color"), "clouds": kv["Cloud Texture"]}


def leveled_creatures(db, lid, depth=0):
    """Every creature a leveled creature list can give (following nested lists)."""
    out = set()
    for _, cid in db["LEVC"].get(lid, []) if depth < 5 else []:
        cid = cid.lower()
        if cid in db["LEVC"]:
            out |= leveled_creatures(db, cid, depth + 1)
        elif cid in db["objects"]:
            out.add(cid)
    return out


def spawn_ids(db):
    """Ids scripts and dialogue place at run time (quoted or bare)."""
    texts = list(db["SCPT"].values()) + [i.zstr("BNAM") or "" for d in db["dialogue"] for i in d["infos"]]
    out = set()
    for t in texts:
        for m in re.finditer(r'place(?:atpc|atme|item|itemcell)[\s,]+(?:"([^"]+)"|([^\s,"]+))', t, re.I):
            out.add((m.group(1) or m.group(2)).strip().lower())
    return out


def town_cells(db, town):
    """Exterior grid cells named `town`."""
    return [xy for xy, rec in db["CELL"].items() if isinstance(xy, tuple) and (rec.id or "").lower() == town.lower()]


def exterior_name(db, xy):
    """What GetPCCell and door labels call an exterior cell: its own name, else its region's."""
    rec = db["CELL"].get(xy)
    if rec is not None and rec.id:
        return rec.id
    region = rec.zstr("RGNN") if rec is not None else None
    return db["REGN"].get((region or "").lower(), "Wilderness")


SEA_DEPTH = 100.0      # ground this far under the water counts as open water


def sea_coverage(terrain, gx, gy):
    """Share of an exterior cell's ground more than SEA_DEPTH under the (single, z = 0) water level:
    a coast is a third or more, a river a narrow strip of a few percent (the shore sound uses it)."""
    tx, ty = gx - terrain.x0, gy - terrain.y0
    if not terrain.has_land[ty, tx]:
        return 1.0
    h = terrain.h[ty * 64:ty * 64 + 65, tx * 64:tx * 64 + 65]
    return round(float((h < -SEA_DEPTH).mean()), 3)


def exterior_file(xy):
    return "ext_%s%d_%s%d" % ("m" if xy[0] < 0 else "", abs(xy[0]), "m" if xy[1] < 0 else "", abs(xy[1]))


def street_spawn(db, town, core):
    """Where a level without character creation starts: in front of the town door (an interior's
    exit into the streets) nearest the middle of the walkable area. (feet position, yaw) or None."""
    lo = (core[0] * CELL_SIZE, core[1] * CELL_SIZE)
    hi = ((core[2] + 1) * CELL_SIZE, (core[3] + 1) * CELL_SIZE)
    mid = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2)
    doors = []
    for name, cell in db["CELL"].items():
        if not (isinstance(name, str) and name.lower().startswith(town.lower() + ",")):
            continue
        for r in cell_refs(cell):
            d = r.get("dest")
            if d is None or r.get("dest_cell") or not (lo[0] <= d[0] < hi[0] and lo[1] <= d[1] < hi[1]):
                continue
            doors.append(d)
    if not doors:
        return None
    # Street level: leave out doors high above the lowest ones (towers, upper floors, rooftops)
    low = min(d[2] for d in doors)
    doors = [d for d in doors if d[2] <= low + 400]
    d = min(doors, key=lambda d: (d[0] - mid[0]) ** 2 + (d[1] - mid[1]) ** 2)
    return d[:3], d[5]


def door_dest(db, cell_xy, door_id, into_cell):
    ext = db["CELL"][cell_xy]
    for r in cell_refs(ext):
        if r["id"].lower() == door_id and r.get("dest_cell") == into_cell:
            return r["dest"]
    raise SystemExit(f"door {door_id} not found in exterior {cell_xy}")


def modular_mods(stage_dir):
    """Export stable ESP IDs and their ESP masters without leaking host paths."""
    path = stage_dir / "load-order.json"
    if not path.is_file():
        return []
    staged = json.loads(path.read_text(encoding="utf-8"))
    plugins = staged.get("plugins", [])
    by_name = {p["name"].casefold(): p.get("id", "") for p in plugins}
    mods = []
    for plugin in plugins:
        if not plugin.get("id"):
            continue                       # core and expansion ESMs stay enabled
        dependencies = []
        for master in plugin.get("masters", []):
            key = master.casefold()
            if key != "morrowind.esm" and key not in by_name:
                raise ValueError(f"{plugin['name']}: unknown master {master}")
            if by_name.get(key):
                dependencies.append(by_name[key])
        mods.append({"id": plugin["id"], "name": plugin["name"],
                     "masters": dependencies, "records": plugin.get("records", 0)})
    return mods


def cell_header_record(version):
    return Record("CELL", version["flags"],
                  [(tag, base64.b64decode(payload)) for tag, payload in version["subs"]])


def cell_header_metadata(record, file):
    data = record.get("DATA")
    if data is None or len(data) < 4:
        raise ValueError("CELL header has no DATA flags")
    return {"file": file, "nosleep": bool(struct.unpack_from("<I", data)[0] & 4),
            "region": (record.zstr("RGNN") or "").lower(), "name": record.id or ""}


def interior_header_geometry_key(record):
    """Only header fields that Converter.interior bakes into .cel/.act."""
    flags = struct.unpack_from("<I", record.get("DATA"))[0]
    outdoor, water = bool(flags & 128), bool(flags & 2)
    water_z = 0.0
    if water:
        for tag, payload in record.subs:
            if tag == "FRMR":
                break
            if tag == "WHGT":
                water_z = struct.unpack("<f", payload)[0]
            elif tag == "INTV":
                water_z = float(struct.unpack("<i", payload)[0])
    return outdoor, water, None if outdoor else record.get("AMBI"), water_z


def main():
    faulthandler.enable()        # a native crash prints where it happened
    ap = argparse.ArgumentParser()
    ap.add_argument("--max-tex", type=int, default=256, help="largest texture edge (texels)")
    ap.add_argument("--towns", default=",".join(TOWNS),
                    help="comma-separated towns; the walkable land is the rectangle around them all")
    ap.add_argument("--interiors", choices=["all", "office", "none"], default="all",
                    help="every interior of the towns, only the Census and Excise Office, or none")
    ap.add_argument("--margin", type=int, default=1, help="walkable cells beyond the towns' rectangle")
    ap.add_argument("--weather", default="Clear", help="Morrowind.ini weather section for the exterior")
    ap.add_argument("--force", action="store_true", help="re-encode textures and sounds")
    ap.add_argument("--world", action="store_true",
                    help="the whole island: every interior, all land walkable (with MW3DS_OUT=out/world to try it)")
    ap.add_argument("--modular-esps", action="store_true", help="stage ESP record versions for selection when a pack reloads")
    args = ap.parse_args()

    t0 = time.time()
    db = load_db()
    reference_variants = []
    header_history = {}
    if args.modular_esps:
        history_path = DATA_FILES.parent / "cell-reference-variants.json"
        if not history_path.is_file():
            raise ValueError(f"Missing {history_path}; restage the plugins before modular conversion")
        reference_variants = json.loads(history_path.read_text(encoding="utf-8"))["reference_variants"]
        header_path = DATA_FILES.parent / "cell-header-variants.json"
        if not header_path.is_file():
            raise ValueError(f"Missing {header_path}; restage the plugins before modular conversion")
        for row in json.loads(header_path.read_text(encoding="utf-8"))["header_variants"]:
            key = row["cell"].lower() if isinstance(row["cell"], str) else tuple(row["cell"])
            header_history[key] = row["versions"]
    arch = Archives()
    ini = read_ini()
    print(f"ESM loaded in {time.time() - t0:.1f}s")

    textures = TextureSet(arch, args.max_tex, args.force)
    unshard_cells()              # the converter (and its cache) works on cells/<file>.*
    conv = Converter(db, arch, textures, reference_variants)
    towns = [t.strip() for t in args.towns.split(",") if t.strip()]
    chargen = TOWN.lower() in (t.lower() for t in towns) and args.interiors != "none"

    # Walkable land: the rectangle around every town (plus a margin); one more ring of cells around
    # it is converted as coarse terrain and water only, so the view never ends at a hard edge
    named = [xy for t in towns for xy in town_cells(db, t)] or [EXTERIOR]
    for t in towns:
        if not town_cells(db, t):
            print(f"  warning: no exterior cells are named {t!r}")
    x0, x1 = min(x for x, _ in named) - args.margin, max(x for x, _ in named) + args.margin
    y0, y1 = min(y for _, y in named) - args.margin, max(y for _, y in named) + args.margin
    if chargen:
        x0, x1 = min([x0] + [x for x, _ in QUEST_CELLS]), max([x1] + [x for x, _ in QUEST_CELLS])
        y0, y1 = min([y0] + [y for _, y in QUEST_CELLS]), max([y1] + [y for _, y in QUEST_CELLS])
    if args.world:
        land = [xy for xy in db["CELL"] if isinstance(xy, tuple)]
        x0, x1 = min(x for x, _ in land), max(x for x, _ in land)
        y0, y1 = min(y for _, y in land), max(y for _, y in land)
    walk = (x0 * CELL_SIZE, y0 * CELL_SIZE, (x1 + 1) * CELL_SIZE, (y1 + 1) * CELL_SIZE)
    terrain = Terrain(db, x0 - 1, y0 - 1, x1 + 1, y1 + 1)
    print(f"land: walkable cells {x0}..{x1} x {y0}..{y1} ({(x1 - x0 + 1) * (y1 - y0 + 1)} cells) "
          f"+ a horizon ring", flush=True)

    interiors = [START_CELL, OFFICE_CELL] if chargen else []
    if args.world:
        interiors += sorted(n for n in db["CELL"] if isinstance(n, str) and n not in (START_CELL, OFFICE_CELL))
    elif args.interiors == "all":
        for t in towns:
            interiors += sorted(n for n in db["CELL"] if isinstance(n, str) and n.lower().startswith(t.lower() + ",")
                                and n not in (START_CELL, OFFICE_CELL))
        if chargen:
            interiors += sorted(n for n in db["CELL"] if isinstance(n, str)
                                and any(n.lower().startswith(q.lower()) for q in QUEST_INTERIORS))

    # Where a game without character creation starts: in front of a door in the first town
    spawn = None if chargen else street_spawn(db, towns[0], (x0, y0, x1, y1))
    start_xy = (int(spawn[0][0] // CELL_SIZE), int(spawn[0][1] // CELL_SIZE)) if spawn else \
        (named[0] if not chargen else None)

    outdoor_weather = weather(ini, args.weather)
    cells = []
    header_variants = []
    header_geometry = set()
    object_geometry = []
    mesh_geometry = []
    geometry_refs = {}                 # base cell filename -> alternate filename -> refs
    print(f"converting {len(interiors)} interiors + {(x1 - x0 + 3) * (y1 - y0 + 3)} exterior cells", flush=True)
    failed = []                            # cells that didn't convert: left out, reported at the end
    for name in interiors:
        cspawn = None
        if name == START_CELL:
            cspawn = (START_SPAWN[0], math.radians(START_SPAWN[1]))
        elif name == OFFICE_CELL:
            entry = door_dest(db, EXTERIOR, ENTRY_DOOR, OFFICE_CELL)
            cspawn = (entry[:3], entry[5])
        try:
            c = conv.interior(name, spawn=cspawn, outdoor_weather=outdoor_weather)
            model_bases = {c["file"]: (None, c)}
            model_results = {}
            if args.modular_esps and name.lower() in header_history:
                versions = header_history[name.lower()]
                packaged = []
                latest_geometry = interior_header_geometry_key(db["CELL"][name])
                for index, version in enumerate(versions):
                    record = cell_header_record(version)
                    file = c["file"]
                    if index < len(versions) - 1 and interior_header_geometry_key(record) != latest_geometry:
                        file = f"{c['file']}_head_v{index}"
                        older = conv.interior(name, spawn=cspawn, outdoor_weather=outdoor_weather,
                                              header_record=record, file=file)
                        if older["refs"] != c["refs"]:
                            raise ValueError(f"CELL header variant changed reference indices in {name}")
                        header_geometry.add(file)
                        model_bases[file] = (record, older)
                    packaged.append({"source": version["source"], **cell_header_metadata(record, file)})
                header_variants.append({"id": c["file"], "versions": packaged})
            if args.modular_esps:
                chains = model_chains(db, c["refs"])
                mesh_contexts = {file: (file, {}) for file in model_bases}
                def convert_model(base, overrides, filename):
                    header, _ = model_bases[base]
                    result = conv.interior(name, spawn=cspawn, outdoor_weather=outdoor_weather,
                                           header_record=header, file=filename, object_overrides=overrides)
                    model_results[filename] = result
                    mesh_contexts[filename] = (base, overrides)
                    return result
                profiles = build_object_geometry(chains, {file: result for file, (_, result) in model_bases.items()},
                                                 convert_model)
                if profiles:
                    object_geometry.append({"id": c["file"], **profiles})
                mesh_count = 0
                for base, (original_base, overrides) in list(mesh_contexts.items()):
                    baseline = model_results.get(base) or model_bases[base][1]
                    assets = mesh_chains(db, arch, baseline["refs"], overrides)
                    def convert_mesh(choices, filename):
                        with conv.mesh_choices(choices):
                            return convert_model(original_base, overrides, filename)
                    packaged = build_mesh_geometry(assets, base, baseline, convert_mesh)
                    if packaged:
                        mesh_count += len(packaged["profiles"])
                        if mesh_count > 1024:
                            raise ValueError(f"Too many combined mesh geometry profiles for {name}")
                        mesh_geometry.append({"id": c["file"], **packaged})
            geometry_refs[c["file"]] = {file: result["refs"] for file, (_, result) in model_bases.items()
                                         if file != c["file"]}
            geometry_refs[c["file"]].update({file: result["refs"] for file, result in model_results.items()})
        except Exception as e:
            if os.getenv("MW3DS_TRACE_FAILED_CELLS") == "1":
                import traceback
                traceback.print_exc()
            print(f"  FAILED {name}: {type(e).__name__}: {e}", flush=True)
            failed.append((name, f"{type(e).__name__}: {e}"))
            continue
        # CELL DATA flag 4: sleeping here is illegal (only waiting, or a bed)
        nosleep = bool(struct.unpack("<I", db["CELL"][name].get("DATA")[:4])[0] & 4)
        cells.append(dict(c, name=name, interior=True, nosleep=nosleep))
    grid = {}
    land_geometry = {}
    for gy in range(y0 - 1, y1 + 2):
        for gx in range(x0 - 1, x1 + 2):
            walkable = x0 <= gx <= x1 and y0 <= gy <= y1
            name = exterior_name(db, (gx, gy))
            try:
                c = conv.exterior_cell(gx, gy, terrain, walk, outdoor_weather, walkable, name,
                                       exterior_file((gx, gy)), spawn if (gx, gy) == start_xy else None)
                model_bases = {c["file"]: (terrain, None, c)}
                model_results = {}
                if args.modular_esps:
                    affected = sorted((xy, db["land_variants"][xy])
                                      for nx in range(max(terrain.x0, gx - 1),
                                                      min(terrain.x0 + terrain.nx, gx + 2))
                                      for ny in range(max(terrain.y0, gy - 1),
                                                      min(terrain.y0 + terrain.ny, gy + 2))
                                      if (xy := (nx, ny)) in db["land_variants"])
                    tile_values = terrain.cell_tile_values(gx, gy)
                    for _, chain in affected:
                        for _, record in chain:
                            tile_values.update(int(value) for value in np.unique(land_textures(record)))
                    ltex = sorted((index, db["ltex_variants"][index])
                                  for value in tile_values if value and (index := value - 1) in db["ltex_variants"])
                    sources = sorted({source for _, chain in affected for source, _ in chain if source}
                                     | {source for _, chain in ltex for source, _ in chain if source})
                    if len(sources) > 10:
                        raise ValueError(f"{gx},{gy} has {len(sources)} independent terrain sources; "
                                         "the converter cannot pack every combination")
                    base_file = exterior_file((gx, gy))
                    def fingerprint(data, texture_names=None):
                        return (data.cell_fingerprint(gx, gy),
                                tuple((value, ltex_path(db, arch, value, texture_names))
                                      for value in sorted(data.cell_tile_values(gx, gy))))
                    base_hash = fingerprint(terrain)
                    profiles, seen = [], set()
                    for mask in range((1 << len(sources)) if affected or ltex else 0):
                        disabled = {source for bit, source in enumerate(sources) if mask & (1 << bit)}
                        versions = tuple(next((i for i in range(len(chain) - 1, -1, -1)
                                               if not chain[i][0] or chain[i][0] not in disabled), -1)
                                         for _, chain in [*affected, *ltex])
                        if versions in seen:
                            continue
                        seen.add(versions)
                        overrides = {xy: chain[index][1] if index >= 0 else None
                                     for (xy, chain), index in zip(affected, versions[:len(affected)])}
                        ltex_overrides = {key: chain[index][1] if index >= 0 else None
                                          for (key, chain), index in zip(ltex, versions[len(affected):])}
                        alternate = terrain.with_records(gx, gy, db, overrides)
                        filename = base_file
                        if fingerprint(alternate, ltex_overrides) != base_hash:
                            filename = f"{base_file}_land_p{len(profiles)}"
                            older = conv.exterior_cell(gx, gy, alternate, walk, outdoor_weather, walkable,
                                                       name, filename, spawn if (gx, gy) == start_xy else None,
                                                       ltex_overrides=ltex_overrides)
                            validate_land_references(c, older, f"{gx},{gy}")
                            model_bases[filename] = (alternate, ltex_overrides, older)
                        profiles.append({"versions": versions, "file": filename})
                    if any(profile["file"] != base_file for profile in profiles):
                        land_geometry[(gx, gy)] = {
                            "neighbors": [f"{xy[0]},{xy[1]}" for xy, _ in affected],
                            "textures": [str(key) for key, _ in ltex],
                            "profiles": profiles}
                    borrowed_ids = EXTERIOR_COLLISION_SPILLS.get((gx, gy), (None, ()))[1]
                    chains = model_chains(db, c["refs"], borrowed_ids)
                    mesh_contexts = {file: (file, {}) for file in model_bases}
                    def convert_model(base, object_overrides, filename):
                        land, texture_names, _ = model_bases[base]
                        result = conv.exterior_cell(gx, gy, land, walk, outdoor_weather, walkable,
                                                    name, filename, spawn if (gx, gy) == start_xy else None,
                                                    ltex_overrides=texture_names,
                                                    object_overrides=object_overrides)
                        model_results[filename] = result
                        mesh_contexts[filename] = (base, object_overrides)
                        return result
                    model_profiles = build_object_geometry(
                        chains, {file: result for file, (_, _, result) in model_bases.items()}, convert_model)
                    if model_profiles:
                        object_geometry.append({"id": c["file"], **model_profiles})
                    mesh_count = 0
                    for base, (original_base, overrides) in list(mesh_contexts.items()):
                        baseline = model_results.get(base) or model_bases[base][2]
                        assets = mesh_chains(db, arch, baseline["refs"], overrides, borrowed_ids)
                        def convert_mesh(choices, filename):
                            with conv.mesh_choices(choices):
                                return convert_model(original_base, overrides, filename)
                        packaged = build_mesh_geometry(assets, base, baseline, convert_mesh)
                        if packaged:
                            mesh_count += len(packaged["profiles"])
                            if mesh_count > 1024:
                                raise ValueError(f"Too many combined mesh geometry profiles for {gx},{gy}")
                            mesh_geometry.append({"id": c["file"], **packaged})
                    geometry_refs[c["file"]] = {file: result["refs"] for file, (_, _, result) in model_bases.items()
                                                 if file != c["file"]}
                    geometry_refs[c["file"]].update({file: result["refs"] for file, result in model_results.items()})
            except Exception as e:
                print(f"  FAILED exterior {gx},{gy}: {type(e).__name__}: {e}", flush=True)
                failed.append((f"exterior {gx},{gy}", f"{type(e).__name__}: {e}"))
                continue
            c = dict(c, name=name, interior=False, grid=[gx, gy], sea=sea_coverage(terrain, gx, gy))
            if args.modular_esps and (gx, gy) in header_history:
                versions = header_history[(gx, gy)]
                header_variants.append({"id": c["file"], "versions": [
                    {"source": version["source"],
                     **cell_header_metadata(cell_header_record(version), c["file"])}
                    for version in versions]})
            grid[(gx, gy)] = c
            if (gx, gy) == start_xy:
                cells.insert(0, c)                 # the level starts here
            else:
                cells.append(c)

    # Door routing: exterior destinations (no cell name) land in the grid cell under them
    names = {c["name"] for c in cells if c["interior"]}
    # Actors: one per NPC / creature record, however many times it is placed (creatures are placed
    # hundreds of times); cells' references point at the record's entry
    actor_index, actor_records, actor_cells = {}, [], []
    for c in cells:
        c["actor_map"] = []
        for r in c["npcs"]:
            k = r.id.lower()
            if k not in actor_index:
                actor_index[k] = len(actor_records)
                actor_records.append(r)
                actor_cells.append(set())
            actor_cells[actor_index[k]].add(c["name"])
            c["actor_map"].append(actor_index[k])
    # Creatures and NPCs scripts place at run time (PlaceAtPC / PlaceAtMe): an actor entry each, and their
    # mesh library (the 3DS builds them where the script says)
    spawns = {}
    # ... and the creatures summoning spells call up
    summons = {k for k, r in db["objects"].items() if r.tag == "CREA" and k.endswith("_summon")}
    sleepers = set()
    for lid in db["LEVC"]:
        sleepers |= leveled_creatures(db, lid)
    # ... and the creatures the soul gem tests (tools/test/cases/openmw-spec-world.txt) place by hand
    test_spawns = {"ancestor_guardian_fgdd", "dagoth daynil", "netch_bull_ranched", "kwama queen_abaesen",
                  "centurion_spider_tga1", "netch_betty_ilgn", "guar"}
    # Expansion quests can place an actor by a computed ID. Include actors
    # absent from all initial cells so those quests have a mesh and definition.
    unplaced = {k for k, rec in db["objects"].items()
                if rec.tag in ("NPC_", "CREA") and k not in actor_index}
    for sid in sorted(spawn_ids(db) | summons | sleepers | test_spawns | unplaced):
        rec = db["objects"].get(sid)
        if rec is None and sid in db["LEVC"]:
            rec = resolve_leveled(db, sid)
        if rec is None or rec.tag not in ("NPC_", "CREA"):
            continue
        if args.modular_esps:
            with arch.capture_dependencies() as dependency_reads:
                made = conv.spawn_library(rec)
                if rec.tag == 'NPC_' or (rec.get('FLAG') and struct.unpack_from('<i', rec.get('FLAG'))[0] & 1):
                    from animlayers import BASE
                    conv.npcs.nif(BASE)
            baseline_media = dict(conv.last_actor_media)
            if made and not conv.library_meshes.get(rec.id.lower()):
                baseline_media.update(lib='', skel=-1)
            conv.actor_baselines[(record_fingerprint(rec), None)] = (baseline_media, dict(dependency_reads))
        else:
            made = conv.spawn_library(rec)
        if not made:
            continue
        k = rec.id.lower()
        if k not in actor_index:
            actor_index[k] = len(actor_records)
            actor_records.append(rec)
            actor_cells.append(set())
        spawns[sid] = {"actor": actor_index[k], "lib": made[0], "skeleton": made[1], "type": rec.tag}
    print(f"placeable at run time: {len(spawns)} creatures / NPCs", flush=True)
    owned_refs, owner_mismatch = 0, []
    for c in cells:
        for ref in c["refs"]:
            d = ref.get("dest")
            if d is not None:
                if d["cell"] is None:
                    xy = (int(d["pos"][0] // CELL_SIZE), int(d["pos"][1] // CELL_SIZE))
                    if xy in grid and x0 <= xy[0] <= x1 and y0 <= xy[1] <= y1:
                        d["cell"], d["grid"] = grid[xy]["name"], list(xy)
                    else:
                        d["cell"], d["unconverted"] = exterior_name(db, xy), True
                elif d["cell"] not in names:
                    d["unconverted"] = True
                if ref["id"].lower() in END_DOORS:
                    d["end"] = True
            if "actor" in ref:
                ref["actor"] = c["actor_map"][ref["actor"]]     # the record's entry in game.json "actors"
        # Path grid in world coordinates (exterior points are stored relative to the cell's corner)
        path_key = c["name"] if c["interior"] else tuple(c["grid"])
        path_grid = None if c["interior"] else c["grid"]
        path = pathgrid_entry(db["PGRD"].get(path_key), path_grid)
        path_variants = ([{"source": source, "pathgrid": pathgrid_entry(version, path_grid)}
                          for source, version in db["pgrd_variants"].get(path_key, [])]
                         if args.modular_esps else [])
        # Owners (theft, rented beds): added here, the cell cache doesn't hold them
        rec = db["CELL"].get(c["name"] if c["interior"] else tuple(c["grid"]))
        owners = ref_owners(rec, db["LEVC"]) if rec is not None else []
        if len(owners) == len(c["refs"]):
            for ref, own in zip(c["refs"], owners):
                for k in ("owner", "ofac", "orank", "oglob", "trap", "lev"):
                    ref.pop(k, None)
                ref.update(own)
                owned_refs += bool(own)
        elif any("variant" in ref for ref in c["refs"]):
            # The staged CELL has only its latest FRMR blocks. Historical
            # versions were appended by convert_cell and carry their own tags.
            owned_refs += sum(any(k in ref for k in ("owner", "ofac", "orank", "oglob", "trap", "lev"))
                              for ref in c["refs"])
        elif c["refs"] and owners:
            owner_mismatch.append(c["name"])
        with open(OUT / "cells" / (c["file"] + ".json"), "w") as f:
            json.dump(dict({"name": c["name"], "refs": c["refs"]},
                           **({"pathgrid": path} if path else {}),
                           **({"pathgrid_variants": path_variants} if path_variants else {})),
                      f, separators=(",", ":"))
        geometry_fields = {"type", "bbox", "ranges", "col", "door_mesh", "object_absent"}
        for filename, alternate in geometry_refs.get(c["file"], {}).items():
            if len(alternate) != len(c["refs"]):
                raise ValueError(f"Alternate geometry changed reference count in {filename}")
            chosen = []
            for ref, base_ref in zip(alternate, c["refs"]):
                merged = {key: value for key, value in base_ref.items() if key not in geometry_fields}
                merged.update({key: value for key, value in ref.items() if key in geometry_fields})
                chosen.append(merged)
            with open(OUT / "cells" / (filename + ".json"), "w") as f:
                json.dump(dict({"name": c["name"], "refs": chosen},
                               **({"pathgrid": path} if path else {}),
                               **({"pathgrid_variants": path_variants} if path_variants else {})),
                          f, separators=(",", ":"))

    print(f"owned objects: {owned_refs}" + (f"; owners not matched in {len(owner_mismatch)} cells: "
          f"{owner_mismatch[:5]}" if owner_mismatch else ""), flush=True)
    # Previous NPC_/CREA versions need their own meshes when their ESP's latest
    # equipment or body changes. Keep these libraries alongside the selected
    # actor; a reload chooses the earlier record without rebuilding the pack.
    actor_variant_media = {}
    if args.modular_esps:
        for aid, chain in db["object_variants"].items():
            if aid not in actor_index or not all(rec.tag in ("NPC_", "CREA") for _, rec in chain):
                continue
            for version_index, (_, rec) in enumerate(chain[:-1]):
                media = conv.spawn_library(rec, f"espv_{actor_index[aid]}_{version_index}")
                if media:
                    actor_variant_media[(aid, version_index)] = dict(conv.last_actor_media)
    actor_media_rows = []
    if args.modular_esps:
        # Probe every baseline before allocating source-specific skeletons, so
        # the ordinary cached skeleton registry keeps consecutive stable slots.
        media_inputs = []
        record_inputs = RecordInputs(db, arch)
        for record in actor_records:
            aid = record.id.lower()
            chain = db['object_variants'].get(aid, [('', record)])
            for version_index, (_, version_record) in enumerate(chain):
                baseline_key = None if version_index == len(chain) - 1 else f'espv_{actor_index[aid]}_{version_index}'
                # Establish the baseline registry before any alternate source allocates slots.
                if not prepare_actor_dependencies(conv, version_record, record_inputs): continue
                snapshot = conv.actor_baselines.get((record_fingerprint(version_record), baseline_key))
                if not snapshot or not arch.dependencies_current(snapshot[1]):
                    conv.convert_actor_media(version_record, {}, None, baseline_key)
                media_inputs.append((aid, version_index, version_record, baseline_key))
                if len(media_inputs) % 250 == 0:
                    print(f'  actor dependency baselines: {len(media_inputs)} prepared', flush=True)
        for ordinal, (aid, version_index, record, baseline_key) in enumerate(media_inputs, 1):
            row = build_actor_dependencies(conv, record, version_index, baseline_key, record_inputs, prepared=True)
            if row:
                actor_media_rows.append(row)
            if ordinal % 250 == 0:
                print(f'  actor dependency profiles: {ordinal}/{len(media_inputs)}', flush=True)
        print(f'  actor mesh assets: {len(actor_media_rows)} records, '
              f'{sum(len(row["profiles"]) for row in actor_media_rows)} source choices', flush=True)
    # Cell files a previous level left behind
    keep = {c["file"] for c in cells} | {"actors"} | {f"skel_{k}" for k in range(len(conv.skeletons))}
    for variant in land_geometry.values():
        keep.update(profile["file"] for profile in variant["profiles"])
    for variant in object_geometry:
        keep.update(profile["file"] for profile in variant["profiles"])
    for variant in mesh_geometry:
        keep.update(profile["file"] for profile in variant["profiles"])
    keep.update(header_geometry)
    for p in (OUT / "cells").glob("*"):
        if p.is_file() and p.stem not in keep:
            p.unlink()
    # Skeletons and their animations, each once for every cell's actors (skel_<k>.skl): the 3DS reads
    # only those its actors use
    # NPC skeletons: base_anim under base_anim_female's few groups, swimming and turning (tools/convert/animlayers.py)
    print("  npc skeletons:", ", ".join(npc_skeletons(conv)))
    for k, sk in enumerate(conv.skeletons):
        write_skeletons(OUT / "cells" / f"skel_{k}.skl", [sk])
    conv.save_cache()
    print(f"cells: {len(cells)}, {conv.cached} unchanged since the last run (cell cache)")
    print(f"skeletons: {len(conv.skeletons)}, "
          f"{sum((OUT / 'cells' / f'skel_{k}.skl').stat().st_size for k in range(len(conv.skeletons))) // 1024} KB")

    game, voices, errors = build_game.build(db, cells, actor_records, actor_cells, modular_esps=args.modular_esps)
    if args.modular_esps:
        game["mods"] = modular_mods(DATA_FILES.parent)
        game["esp_switches_version"] = 1
        game["geometry_reference_version"] = 1
        game["reference_variants"] = [{"id": row["id"], "sources": [v["source"] for v in row["versions"]]}
                                      for row in reference_variants]
        game["cell_header_variants"] = header_variants
        game["land_variants"] = [{"id": f"{grid[0]},{grid[1]}",
                                  "sources": [source for source, _ in chain]}
                                 for grid, chain in db["land_variants"].items()]
        game["ltex_variants"] = [{"id": str(index), "sources": [source for source, _ in chain]}
                                 for index, chain in db["ltex_variants"].items()]
        game["land_geometry"] = [{"id": f"{grid[0]},{grid[1]}", **variant}
                                 for grid, variant in land_geometry.items()]
        game["object_geometry"] = object_geometry
        game["mesh_geometry"] = mesh_geometry
        game['actor_media'] = actor_media_rows
        for row in game["dialogue_variants"]:
            for version in row["versions"]:
                info = version["info"]
                if info is not None and info["sound"]:
                    voices.append(info["sound"])
        print(f"  modular ESPs: {len(game['dialogue_variants'])} INFO chains, "
              f"{len(game['script_variants'])} SCPT chains, "
              f"{len(game['global_variants'])} GLOB chains, "
              f"{len(game['gmst_variants'])} GMST chains, "
              f"{len(game['race_variants'])} RACE chains, "
              f"{len(game['class_variants'])} CLAS chains, "
              f"{len(game['birthsign_variants'])} BSGN chains, "
              f"{len(game['faction_variants'])} FACT chains, "
              f"{len(game['actor_variants'])} actor chains, "
              f"{len(game['object_variants'])} object chains, "
              f"{len(game['spell_variants'])} SPEL chains, "
              f"{len(game['enchantment_variants'])} ENCH chains, "
              f"{len(game['sound_variants'])} SOUN chains, "
              f"{len(game['leveled_item_variants'])} LEVI chains, "
              f"{len(db['leveled_creature_variants'])} LEVC chains, "
              f"{len(game['magic_effect_variants'])} MGEF chains", flush=True)
    # Travel services: keep the destinations inside the level, named like doors are
    actor_entries = [*game["actors"], *(v["actor"] for row in game.get("actor_variants", [])
                                        for v in row["versions"])]
    for a in actor_entries:
        dests = []
        for pos, rot, cell in a.pop("travel", []):
            if cell is not None:
                if cell in names:
                    dests.append({"cell": cell, "pos": pos, "rot": rot})
                continue
            xy = (int(pos[0] // CELL_SIZE), int(pos[1] // CELL_SIZE))
            if xy in grid and x0 <= xy[0] <= x1 and y0 <= xy[1] <= y1:
                dests.append({"cell": grid[xy]["name"], "grid": list(xy), "pos": pos, "rot": rot})
        if dests:
            a["travel"] = dests
    print(f"  travel: {sum(len(a.get('travel', [])) for a in game['actors'])} destinations inside the level "
          f"({', '.join(sorted({d['cell'] for a in game['actors'] for d in a.get('travel', [])}))})")
    game["chargen"] = chargen
    # Where a game started in a town (past character creation) puts the player: in front of the
    # town door nearest the middle of that town's own cells
    game["spawn"] = spawns
    # Day and night: the weather's colours at sunrise, day, sunset and night (Morrowind.ini)
    wkv = dict(WEATHER_DEFAULTS, **ini_section(ini, f"Weather {args.weather}"))
    rgb = lambda s: [round(int(c) / 255.0, 4) for c in s.split(",")[:3]]
    game["weather"] = {k.lower(): [rgb(wkv.get(f"{k} {t} Color", wkv.get(f"{k} Day Color", "128,128,128")))
                                   for t in ("Sunrise", "Day", "Sunset", "Night")]
                       for k in ("Sky", "Fog", "Ambient", "Sun")}
    # Every weather (REGN WEAT order): its colours, how thick its fog is by day / night, its ambient loop
    game["weather_types"] = []
    for wname in WEATHER_NAMES:
        sec = dict(WEATHER_DEFAULTS, **ini_section(ini, f"Weather {wname}"))
        game["weather_types"].append({
            "name": wname,
            **{k.lower(): [rgb(sec.get(f"{k} {t} Color", sec.get(f"{k} Day Color", "128,128,128")))
                           for t in ("Sunrise", "Day", "Sunset", "Night")] for k in ("Sky", "Fog", "Ambient", "Sun")},
            # (not "fog": that key holds the fog colours above, and this overwrote them: black fog)
            "fog_depth": [float(sec.get("Land Fog Day Depth", "0.69")), float(sec.get("Land Fog Night Depth", "0.69"))],
            "sound": next((sec[k].lower() for k in ("Ambient Loop Sound ID", "Rain Loop Sound ID")
                           if sec.get(k, "None").lower() not in ("", "none")), ""),
            # what OpenMW's Weather class reads besides colours (weather.cpp): transition speed (Hz, real time),
            # wind, glare view, rain threshold, thunder, clouds maximum, rain falling
            **{key: ini_float(sec, name, WEATHER_VALUES[wname][i]) for i, (key, name) in enumerate(WEATHER_KEYS)},
        })
    wsec = ini_section(ini, "Weather")
    game["weather_hours"] = ini_float(wsec, "Hours Between Weather Changes", 20.0)
    # the day's boundaries and how far each colour channel leads / lags them (order sky, fog, ambient, sun)
    game["weather_clock"] = {
        "sunrise": ini_float(wsec, "Sunrise Time", 6.0), "sunset": ini_float(wsec, "Sunset Time", 18.0),
        "sunrise_duration": ini_float(wsec, "Sunrise Duration", 2.0), "sunset_duration": ini_float(wsec, "Sunset Duration", 2.0),
        "windows": [[ini_float(wsec, f"{ch} {p}", d) for p, d in (("Pre-Sunrise Time", 0.0), ("Post-Sunrise Time", 0.0),
                                                                   ("Pre-Sunset Time", 0.0), ("Post-Sunset Time", 0.0))]
                    for ch in ("Sky", "Fog", "Ambient", "Sun")]}
    # Regions: their weather chances (percent, same order); exterior cells say which region they're in
    game["regions"] = {rid: region_entry(rec) for rid, rec in db["region_records"].items()}
    if args.modular_esps:
        game["region_variants"] = [
            {"id": rid, "versions": [{"source": source, "entry": region_entry(rec)}
                                    for source, rec in chain]}
            for rid, chain in db["region_variants"].items()]
    region_versions = list(game["regions"].values())
    region_versions += [version["entry"] for row in game.get("region_variants", [])
                        for version in row["versions"]]
    for region in region_versions:
        for sid, _ in region["ambient"]:
            rec = db["SOUN"].get(sid)
            if rec is not None and sid not in game["sounds"]:
                d = rec.get("DATA")
                game["sounds"][sid] = {"file": rec.zstr("FNAM"), "volume": d[0] / 255.0, "min": d[1], "max": d[2]}
    # Leveled creature lists (placed creatures and sleep interruptions pick from them by the player's
    # level at run time): "all": any entry up to that level (else only the highest such), "none": the
    # chance (percent) of nothing
    latest_leveled_creatures = {r.id.lower(): r for r in read_records(DATA_FILES / "Morrowind.esm", {"LEVC"})}
    game["leveled"] = {lid: build_game.leveled_creature_entry(rec)
                       for lid, rec in latest_leveled_creatures.items()}
    if args.modular_esps:
        game["leveled_creature_variants"] = [
            {"id": lid, "versions": [{"source": source, "entry": build_game.leveled_creature_entry(rec)}
                                     for source, rec in chain]}
            for lid, chain in db["leveled_creature_variants"].items()
            if lid in latest_leveled_creatures]
    for c in game["cells"]:
        rec = db["CELL"].get(tuple(c["grid"])) if "grid" in c else None
        if not c["interior"]:
            c["exterior_name"] = rec.id or "" if rec is not None else ""
        if rec is not None and rec.zstr("RGNN"):
            c["region"] = rec.zstr("RGNN").lower()
    # their ambient loops (rain, ash storm, blight) and thunder
    for sid in {t["sound"] for t in game["weather_types"] if t["sound"]} | {f"thunder{k}" for k in range(4)}:
        rec = db["SOUN"].get(sid)
        if rec is not None and sid not in game["sounds"]:
            d = rec.get("DATA")
            game["sounds"][sid] = {"file": rec.zstr("FNAM"), "volume": d[0] / 255.0, "min": d[1], "max": d[2]}
    # Divine Intervention (Imperial shrines) and Almsivi Intervention (Tribunal temples) land at these
    # Jail: the prison markers (in towns) send a released player to their destination
    game["markers"] = {"divine": [], "temple": [], "prison": []}
    for xy, rec in db["CELL"].items():
        if isinstance(xy, tuple):
            for r in cell_refs(rec):
                if r["id"].lower() == "prisonmarker" and r.get("dest_cell") in names:
                    game["markers"]["prison"].append({"pos": [*map(float, r["pos"])], "cell": r["dest_cell"],
                                                      "dest": [*map(float, r["dest"][:3]), float(r["dest"][5])]})
                kind = {"divinemarker": "divine", "templemarker": "temple"}.get(r["id"].lower())
                if kind:
                    game["markers"][kind].append([*map(float, r["pos"]), float(r["rot"][2])])
    # Test harness only (GOTO): where a door into each interior cell lands (cell_entries.txt, not game.json).
    # Not a PrisonMarker's: no one lands there (it marks where stolen goods go), and Ebonheart's is outside the
    # garrison's walls, under every floor
    entries = {}
    for key, rec in db["CELL"].items():
        for r in cell_refs(rec):
            dc = r.get("dest_cell")
            if dc and r.get("dest") and dc.lower() not in entries and r["id"].lower() != "prisonmarker":
                d = r["dest"]
                entries[dc.lower()] = f"{dc.lower()}	{d[0]:.0f} {d[1]:.0f} {d[2]:.0f} {d[5]:.3f}"
    (OUT / "cell_entries.txt").write_text("\n".join(entries.values()) + "\n", encoding="latin-1")
    print(f"  cell entries (tests): {len(entries)}")
    # Each actor's mesh library and skeleton: an NPC moved to another cell (PositionCell) is drawn from them
    for a, rec in zip(game["actors"], actor_records):
        a['media_version'] = len(db.get('object_variants', {}).get(rec.id.lower(), [('', rec)])) - 1
        skel = conv.actor_skeleton.get(rec.id.lower())
        if skel is not None:
            a["lib"], a["skel"] = conv.library_path(rec.id.lower()), conv.skel_index[skel]
        if rec.id.lower() in conv.library_media:
            a['media_scale'] = conv.library_media[rec.id.lower()]['scale']
    for row in game.get("actor_variants", []):
        current = game["actors"][actor_index[row["id"]]]
        for version_index, version in enumerate(row["versions"]):
            version['actor']['media_version'] = version_index
            media = actor_variant_media.get((row["id"], version_index))
            if media is not None:
                version["actor"]["lib"], version["actor"]["skel"] = media['lib'], media['skel']
                version['actor']['media_scale'] = media['scale']
            elif version_index == len(row["versions"]) - 1:
                for key in ("lib", "skel", "media_scale"):
                    if key in current:
                        version["actor"][key] = current[key]
    game["town_spawns"] = {}
    for t in towns:
        tc = town_cells(db, t)
        if tc:
            rect = (min(x for x, _ in tc), min(y for _, y in tc), max(x for x, _ in tc), max(y for _, y in tc))
            sp = street_spawn(db, t, rect)
            if sp:
                game["town_spawns"][t.lower()] = [*sp[0], sp[1]]
    print(f"  town spawns: {game['town_spawns']}")
    game["cell"] = cells[0]["file"]
    print(f"  water ambience: {game['ambient']['water'] or 'none found'}, "
          f"starting kit: {len(game['start_items'])} items + {game['skip_chargen_items']}")
    for e in errors:
        print("  warning:", e)
    # First-person arms and held items (before the textures are encoded: they ask for textures too)
    fp = FirstPerson(db, arch, textures, OUT / "fp")
    game["firstperson"] = fp.build(game["objects"])
    if args.modular_esps:
        game['firstperson_record_variants'] = build_firstperson_record_variants(fp, game['objects'])
        game['firstperson_bindings'] = build_firstperson_bindings(fp, game['objects'])
    print(f"first person: {len(game['firstperson']['items'])} items, {fp.write() // 1024} KB")
    if args.modular_esps:
        game['firstperson_media'] = build_firstperson_media(fp)
    game["quiz"] = class_quiz(ini)
    game["levelup"] = ini_section(ini, "Level Up")      # Level2 .. Level20, Default: the level-up texts
    # Every named place outdoors gets a label; the 3DS shows those visited or revealed (ShowMap)
    places = sorted({rec.id for xy, rec in db["CELL"].items() if isinstance(xy, tuple) and rec.id})
    game["map"] = build_map(db, arch, terrain, town_labels(db, places))
    game.update(build_place_names(db, header_history))
    for pattern in ('map_v_*.t3x', 'land/*/map_v_media_*.t3x'):
        for old in OUT.glob(pattern): old.unlink()
    if args.modular_esps:
        game['land_media'] = build_land_media(db, arch, terrain, EXTERIOR_SUN_DIR,
                                             outdoor_weather['sun'], outdoor_weather['ambient'], OUT)
        print(f"  baked terrain/map profiles: {len(game['land_media'])} cells, "
              f"{sum(len(row['profiles']) for row in game['land_media'])} choices", flush=True)
    # The sky's bodies: the sun (and its glare), Masser and Secunda in their 8 phases (full, waning to new,
    # waxing back), the stars; Morrowind.ini's [Moons] and sunrise / sunset times drive them
    phases = ["full", "three_wan", "half_wan", "one_wan", "new", "one_wax", "half_wax", "three_wax"]
    sky_tex = lambda n: textures.request("textures\\" + n + ".dds", 128, True) if arch.exists("textures\\" + n + ".dds") else ""
    moons = ini_section(ini, "Moons")
    wsec = ini_section(ini, "Weather")
    game["sky_bodies"] = {
        "sun": sky_tex("tx_sun_05"), "glare": sky_tex("tx_sun_flash_grey_05"), "stars": sky_tex("tx_stars"),
        "masser": [sky_tex("tx_masser_" + p) for p in phases], "secunda": [sky_tex("tx_secunda_" + p) for p in phases],
        "moons": {m: {k: float(moons.get(f"{m.capitalize()} {k}", "0") or 0) for k in
                      ("Size", "Fade In Start", "Fade In Finish", "Fade Out Start", "Fade Out Finish", "Axis Offset",
                       "Speed", "Daily Increment")} for m in ("masser", "secunda")},
        "sunrise": float(wsec.get("Sunrise Time", "6")), "sunset": float(wsec.get("Sunset Time", "18")),
    }
    # Distant land past the loaded cells (tools/convert/distant.py)
    wx = weather(ini, args.weather)
    dl = build_distant(db, arch, terrain, EXTERIOR_SUN_DIR, wx["sun"], wx["ambient"], OUT / "distant.bin")
    if args.modular_esps:
        game["distant_static_variants"] = build_static_variants(
            db, arch, EXTERIOR_SUN_DIR, wx["sun"], wx["ambient"], reference_variants, OUT)
        print(f"  distant static profiles: {len(game['distant_static_variants'])} cells, "
              f"{sum(len(row['profiles']) for row in game['distant_static_variants'])} choices")
    else:
        for pattern in ('distant_static_v_*.bin', 'distant_land_v_*.bin', 'land/*/distant_land_v_*.bin'):
            for old in OUT.glob(pattern): old.unlink()
    compress_file(OUT / "distant.bin")
    distant_variant_path = OUT / "distant_variants.bin"
    distant_variant_path.unlink(missing_ok=True)
    game['distant_variants'] = False  # joint land_media choices replace the legacy LAND-only sidecar
    print(f"  distant land: {dl['cells']} cells, {dl['samples']} samples")
    print(f"  map: {game['map']['width']} x {game['map']['height']} px, {game['map']['units_per_pixel']:.0f} units per pixel")
    icon_objects = [*game["objects"].values(),
                    *(version["object"] for row in game.get("object_variants", []) for version in row["versions"])]
    ui_effects = dict(game["magic_effects"])
    for row in game.get("magic_effect_variants", []):
        for index, version in enumerate(row["versions"]):
            ui_effects[f"variant:{row['id']}:{index}"] = version["entry"]
    presentation_recipes = [] if args.modular_esps else None
    game["ui"], report = build_ui(arch, ini_section(ini, "Font Color"), icon_objects, ui_effects, presentation_recipes)
    game["art"] = build_art(arch, DATA_FILES.parent if DATA_FILES.suffix else DATA_FILES, presentation_recipes)
    if args.modular_esps:
        game['presentation_media'] = build_presentation_media(arch, presentation_recipes, OUT)
        game['presentation_media_count'] = len(game['presentation_media'])
        print(f"  presentation profiles: {len(game['presentation_media'])} outputs, "
              f"{sum(len(row['profiles']) for row in game['presentation_media'])} choices", flush=True)
    movie_rows = [] if args.modular_esps else None
    game['movies'] = build_movies(DATA_FILES.parent if DATA_FILES.suffix else DATA_FILES,
                                 archive=arch, media_rows=movie_rows)
    game['movie_catalog_version'] = 1
    game['movie_media_count'] = len(movie_rows or [])
    if movie_rows is not None:
        game['movie_media'] = movie_rows
    print(f"  art: {len(game['art']['splash'])} loading screens, {len(game['art']['levelup'])} level-up, "
          f"{len(game['art']['bookart'])} book pictures")
    print(" ", report)
    voices += [q["sound"] for q in game["quiz"] if q["sound"]]

    tstats = textures.encode(modular=args.modular_esps)
    if args.modular_esps:
        game["texture_variants"] = tstats["variants"]
    for e in tstats["failed"][:8]:
        print("  texture skipped:", e)
    print(f"textures: {tstats['count']} ({tstats['encoded']} encoded this run), {tstats['bytes'] // 1024} KB "
          f"in memory at screen-sized resolution vs {tstats['full_bytes'] // 1024} KB at a flat {args.max_tex} cap")
    # What the 3DS linear heap holds: one interior, or the 3 x 3 exterior cells around the player
    # (textures shared between them)
    def footprint(cs):
        geo = sum(c["geometry_bytes"] for c in cs)
        tex = sum(tstats["sizes"].get(n, 0) for n in set(n for c in cs for n in c["textures"]))
        return (geo + tex) / 2 ** 20, geo // 1024, tex // 1024
    for c in cells:
        if c["interior"]:
            mb, geo, tex = footprint([c])
            if mb > LINEAR_BUDGET_MB * 0.5:
                print(f"  {c['name']}: geometry {geo} KB + textures {tex} KB = {mb:.1f} MB linear")
    spots = sorted(((footprint([grid[(gx + i, gy + j)] for i in (-1, 0, 1) for j in (-1, 0, 1)
                                if (gx + i, gy + j) in grid]), (gx, gy))
                    for gx in range(x0, x1 + 1) for gy in range(y0, y1 + 1) if (gx, gy) in grid),
                   key=lambda t: -t[0][0])
    # Every spot and interior, heaviest first: build/memory-<data folder>.txt
    report = ROOT / "build" / f"memory-{OUT.name}.txt"
    report.parent.mkdir(exist_ok=True)
    with open(report, "w", encoding="utf-8") as f:
        f.write(f"linear memory per 3x3 exterior spot and per interior (budget {LINEAR_BUDGET_MB} MB)\n\n")
        for (mb, geo, tex), xy in spots[:40]:
            f.write(f"{mb:5.1f} MB  exterior {xy} {grid[xy]['name']}: geometry {geo} KB, textures {tex} KB\n")
        f.write("\n")
        for mb, c in sorted(((footprint([c])[0], c) for c in cells if c["interior"]), key=lambda t: -t[0])[:40]:
            f.write(f"{mb:5.1f} MB  {c['name']}\n")
    print(f"  memory report: {report}")
    worst = spots[0]
    (mb, geo, tex), xy = worst
    flag = "  <-- over the budget: lower --max-tex" if mb > LINEAR_BUDGET_MB else ""
    print(f"  heaviest exterior spot {xy} ({grid[xy]['name']}): 3x3 cells = geometry {geo} KB + textures {tex} KB "
          f"= {mb:.1f} MB linear{flag}")

    # Sounds
    # (sharded in 64 folders: see textures.shard_dir)
    sdir = OUT / "snd"
    migrate_flat(OUT / "sound", sdir, "*.snd")
    if args.force and sdir.exists():
        for p in sdir.rglob("*.snd"):
            p.unlink()
    audio = SoundSet(arch, OUT, args.modular_esps)
    missing = []
    for sid, s in game["sounds"].items():
        name = audio.convert("Sound\\" + s["file"])
        s["file"] = name
        if name is None:
            missing.append(sid)
    game["sounds"] = {k: v for k, v in game["sounds"].items() if v["file"]}
    for row in game.get("sound_variants", []):
        for version in row["versions"]:
            entry = version["entry"]
            if entry is None:
                continue
            name = audio.convert("Sound\\" + entry["file"])
            if name:
                entry["file"] = name
            else:
                version["entry"] = None
                missing.append(row["id"])
    game["voices"] = {}
    print(f"sounds: {len(game['sounds'])} effects, {len(voices)} voice lines (new ones are decoded from MP3)", flush=True)
    for vi, v in enumerate(voices):
        if vi and vi % 100 == 0:
            print(f"  voices {vi}/{len(voices)}", flush=True)
        name = audio.convert("Sound\\" + v, rate=VOICE_RATE)
        if name:
            game["voices"][v.lower().replace("/", "\\")] = name
        else:
            missing.append(v)
    # VoV's Lua patch selects clips by INFO id at runtime. They need not occur
    # in a vanilla SOUN record or in the old unique-dialogue ESP's Say scripts.
    game["voices"].update(audio.voice_library(VOICE_RATE))
    game.update(audio.music_metadata(MUSIC, MUSIC_BATTLE))
    if args.modular_esps:
        game["audio_media"] = audio.build_profiles()
        game["audio_media_count"] = len(game["audio_media"])
    flush_audio_caches()
    if missing:
        print(f"  {len(missing)} sounds not found in your Morrowind install (harmless, those play silent): "
              f"{missing[:8]}{' ...' if len(missing) > 8 else ''}")
    # Sounds a previous level used but this one doesn't
    used = set(game["voices"].values()) | {s["file"] for s in game["sounds"].values()}
    used.update(v["entry"]["file"] for row in game.get("sound_variants", [])
                for v in row["versions"] if v["entry"] is not None)
    used.update(audio.retained("snd"))
    stale = [p for p in sdir.rglob("*.snd") if p.name not in used]
    for p in stale:
        p.unlink()

    # The big sections go in files of their own: the 3DS parses one at a time (a whole parsed
    # game.json doesn't fit its heap)
    game = finite(game)
    full = dict(game)                     # every section, for the summary below
    for old in OUT.glob("game_*.json"):
        old.unlink()
    split = []
    for key in SPLIT_SECTIONS:
        if key not in game:
            continue
        value = game.pop(key)
        text = json.dumps({key: value}, separators=(",", ":"), allow_nan=False)
        # Big sections in parts (game_<key>_0.json ..): the 3DS parses one at a time, and a parsed
        # section takes several times its size
        parts = max(1, len(text) // PART_BYTES + 1) if isinstance(value, (list, dict)) and len(value) > 1 else 1
        if parts == 1:
            (OUT / f"game_{key}.json").write_text(text)
            split.append(OUT / f"game_{key}.json")
            continue
        items = list(value.items()) if isinstance(value, dict) else value
        chunks, cur, size = [], [], 0
        for item in items:
            n = len(json.dumps(item, separators=(",", ":"), allow_nan=False))
            if cur and size + n > PART_BYTES:
                chunks.append(cur)
                cur, size = [], 0
            cur.append(item)
            size += n
        chunks.append(cur)
        for k, chunk in enumerate(chunks):
            p = OUT / f"game_{key}_{k}.json"
            p.write_text(json.dumps({key: dict(chunk) if isinstance(value, dict) else chunk},
                                    separators=(",", ":"), allow_nan=False))
            split.append(p)
    with open(OUT / "game.json", "w") as f:
        json.dump(game, f, separators=(",", ":"), allow_nan=False)
    sizes = {}
    for p in split:
        name = re.sub(r"_\d+$", "", p.stem[5:])
        sizes[name] = sizes.get(name, 0) + p.stat().st_size // 1024
    sizes = sorted(((v, k) for k, v in sizes.items()), reverse=True)
    print("  game data sections (KB): " + ", ".join(f"{n} {k}" for k, n in [(k, n) for n, k in sizes][:6]))
    packed = [OUT / "game.json", *split, *(p for p in (OUT / "cells").glob("*") if p.is_file()), *(OUT / "cells" / "actors").rglob("*.aml"), *(OUT / "fp").glob("*")]
    before = sum(p.stat().st_size for p in packed)
    for p in packed:
        compress_file(p)
    after = sum(p.stat().st_size for p in packed)
    print(f"zlib: cells + fp + game.json {before // 1024} KB -> {after // 1024} KB")
    size = lambda p: sum(x.stat().st_size for x in p.rglob("*") if x.is_file()) // 1024 if p.exists() else 0
    print(f"game.json {(OUT / 'game.json').stat().st_size // 1024} KB: {len(full['cells'])} cells, "
          f"{len(full['actors'])} actors, {len(full['objects'])} objects, "
          f"{len(full['scripts'])} scripts, {len(full['dialogue'])} topics "
          f"({sum(len(t['infos']) for t in full['dialogue'])} responses), {len(full['journal'])} journals; "
          f"cells {size(OUT / 'cells')} KB, textures {size(OUT / 'tex')} KB, "
          f"sound {size(sdir)} KB ({len(full['sounds'])} fx, {len(full['voices'])} voice), "
          f"music {size(OUT / 'music')} KB; total {time.time() - t0:.0f}s")
    if failed:
        print(f"{len(failed)} cells FAILED to convert (left out):")
        for name, err in failed:
            print(f"  {name}: {err}")
        if args.modular_esps:
            raise RuntimeError("modular ESP pack has missing cells")
    shard_cells()
    for row in full.get("texture_variants", []):
        for version in row["versions"]:
            filename = version["file"]
            if not (OUT / "tex" / shard_dir(filename) / filename).is_file():
                raise RuntimeError(f"Texture source missing from pack: {filename}")
    for row in full.get('actor_media', []):
        for profile in row['profiles']:
            if not profile['lib']:
                continue
            if not (OUT / profile['lib']).is_file():
                raise RuntimeError(f'Actor mesh library missing from pack: {profile["lib"]}')
            filename = f'skel_{profile["skel"]}.skl'
            if not (OUT / 'cells' / filename).is_file():
                raise RuntimeError(f'Actor skeleton missing from pack: {filename}')
    for row in full.get('firstperson_media', []):
        for profile in row['profiles']:
            if profile['file'] and not (OUT / 'fp' / profile['file']).is_file():
                raise RuntimeError(f'First-person source file missing from pack: {profile["file"]}')
    for row in full.get('firstperson_record_variants', []):
        for version in row['versions']:
            first = version['first']
            pieces = {first.get('model', '')}
            pieces.update(piece for pair in first.get('slots', {}).values() for piece in pair)
            pieces.update(piece for pair in version['third'].values() for piece in pair)
            for piece in pieces - {''}:
                if not (OUT / 'fp' / (piece + '.fpm')).is_file():
                    raise RuntimeError(f'Earlier first-person record piece missing from pack: {piece}')
    for row in full.get('firstperson_bindings', []):
        for profile in row['profiles']:
            for piece in binding_pieces(row, profile):
                if not (OUT / 'fp' / (piece + '.fpm')).is_file():
                    raise RuntimeError(f'Player BODY/race binding piece missing from pack: {piece}')
    for filename in header_geometry:
        folder = OUT / "cells" / shard_dir(filename)
        for extension in (".cel", ".act", ".json"):
            if not (folder / (filename + extension)).is_file():
                raise RuntimeError(f"CELL header geometry missing from pack: {filename}{extension}")
    for variant in land_geometry.values():
        for filename in {profile["file"] for profile in variant["profiles"]}:
            folder = OUT / "cells" / shard_dir(filename)
            for extension in (".cel", ".act", ".json"):
                if not (folder / (filename + extension)).is_file():
                    raise RuntimeError(f"LAND geometry missing from pack: {filename}{extension}")
    for variant in [*object_geometry, *mesh_geometry]:
        for filename in {profile["file"] for profile in variant["profiles"]}:
            folder = OUT / "cells" / shard_dir(filename)
            for extension in (".cel", ".act", ".json"):
                if not (folder / (filename + extension)).is_file():
                    raise RuntimeError(f"Object geometry missing from pack: {filename}{extension}")
    for variant in full.get("map_variants", []):
        for layer in ("base", "detail"):
            if layer in variant and not (OUT / variant[layer]["file"]).is_file():
                raise RuntimeError(f"LAND map patch missing from pack: {variant[layer]['file']}")
    for variant in full.get("distant_static_variants", []):
        for profile in variant["profiles"]:
            if profile["file"] and not (OUT / profile["file"]).is_file():
                raise RuntimeError(f"Distant static profile missing from pack: {profile['file']}")
    for row in full.get('land_media', []):
        for profile in row['profiles']:
            if profile['distant'] and not land_media_path(OUT, profile['distant']).is_file():
                raise RuntimeError(f"Baked distant land samples missing from pack: {profile['distant']}")
            for layer in ('base', 'detail'):
                image = profile[layer]
                if image and not land_media_path(OUT, image['file']).is_file():
                    raise RuntimeError(f"Baked map patch missing from pack: {image['file']}")
    for row in full.get('presentation_media', []):
        for profile in row['profiles']:
            if profile['entry'] and not (OUT / profile['entry']['file']).is_file():
                raise RuntimeError(f"Presentation source file missing: {profile['entry']['file']}")
    for row in full.get('audio_media', []):
        folder = row['id'].split('/')[0]
        for profile in row['profiles']:
            name = profile['file']
            if name and not (OUT / folder / (shard_dir(name) if folder == 'snd' else '') / name).is_file():
                raise RuntimeError(f'Audio source file missing: {folder}/{name}')
    for name in full.get('music_tracks', {}).values():
        if not (OUT / 'music' / name).is_file():
            raise RuntimeError(f'Music catalog output missing: {name}')
    movie_entries = list(full['movies'].values()) + [profile['entry'] for row in full.get('movie_media', [])
                                                    for profile in row['profiles'] if profile['entry']]
    for entry in movie_entries:
        if not (OUT / entry['file']).is_file() or (entry['sound'] and not (OUT / 'music' / entry['sound']).is_file()):
            raise RuntimeError(f"Movie source output missing: {entry['file']}")
    # Keep the optional world-map transport overlay outside game.json so the
    # 3DS only reads its small route table when that map layer is enabled.
    from transport_routes import convert as convert_transport_routes
    route_count, route_kinds = convert_transport_routes(OUT, OUT / "transport-routes.tsv")
    print(f"  transport map: {route_count} links ({route_kinds})")


def unshard_cells():
    """Cell files back from their subfolders (cells/<xx>/<file>.*) to cells/, where the converter and
    its cache keep them."""
    root = OUT / "cells"
    for d in root.glob("[0-9a-f][0-9a-f]"):
        if d.is_dir():
            for p in d.iterdir():
                p.replace(root / p.name)
            d.rmdir()


def shard_cells():
    """Cell files (.cel / .act / .json) into 64 subfolders by their name (source/datapath.h cellPath):
    the 3DS's SD card scans a whole folder to open or create a file, and the island has ~10000."""
    root = OUT / "cells"
    for p in list(root.iterdir()):
        if p.is_file() and p.suffix in (".cel", ".act", ".json"):
            d = root / shard_dir(p.stem)
            d.mkdir(exist_ok=True)
            p.replace(d / p.name)


if __name__ == "__main__":
    main()
