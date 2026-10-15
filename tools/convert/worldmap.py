"""The map on the bottom screen: a top-down picture of the level's land, one pixel per terrain
vertex (128 units), coloured by each spot's land texture and vertex colour, shaded by the
slope, with the sea in blue. Written as data/map.t3x plus a "map" entry in game.json. Beside it, a 2x-detail copy cut into
2x2 tiles (map_d0.t3x ..) that the map screen loads only where it is zoomed in past the base picture.
"""
import io
import hashlib

import numpy as np
from PIL import Image, ImageChops

from terrain import CELL_SIZE, QUAD, ltex_path
from textures import OUT, encode_image

MAX_SIZE = 1024                  # largest 3DS texture side
SUN = np.array([-0.5, 0.5, 0.7]) / np.linalg.norm([-0.5, 0.5, 0.7])   # light from the north-west, like paper maps


def texture_colour(arch, path, cache):
    try:
        data = arch.read(path)
        key = (path, hashlib.sha256(data).digest())
        if key not in cache:
            img = Image.open(io.BytesIO(data)).convert("RGB").resize((1, 1), Image.BOX)
            cache[key] = np.array(img.getpixel((0, 0)), dtype=float) / 255.0
        return cache[key]
    except Exception as error:
        try:
            version = arch.selected(path)
        except (AttributeError, FileNotFoundError):
            version = None
        if version is not None and '' not in version.sources:
            raise ValueError(f'Invalid source-owned terrain/map texture: {path}') from error
        return np.array([0.45, 0.42, 0.3])


def pad_pot(img):
    """The picture on the smallest power-of-two canvas (3DS textures), dark where it ends."""
    w, h = img.size
    canvas = Image.new("RGB", (max(1 << (w - 1).bit_length(), 8), max(1 << (h - 1).bit_length(), 8)), (20, 20, 24))
    canvas.paste(img, (0, 0))
    return canvas


def build_detail(img, units):
    """img: the picture at `units` a pixel. Cut into 2x2 tiles, each with a one-pixel margin of its
    neighbour (so linear sampling shows no seam); returns the game.json "detail" entry."""
    w, h = img.size
    cuts_x, cuts_y = [0, (w + 1) // 2, w], [0, (h + 1) // 2, h]
    tiles = []
    for j in range(2):
        for i in range(2):
            x0, x1, y0, y1 = cuts_x[i], cuts_x[i + 1], cuts_y[j], cuts_y[j + 1]
            mx0, my0 = max(x0 - 1, 0), max(y0 - 1, 0)       # where the margin starts
            tile = pad_pot(img.crop((mx0, my0, min(x1 + 1, w), min(y1 + 1, h))))
            assert max(tile.size) <= MAX_SIZE
            name = f"map_d{len(tiles)}.t3x"
            encode_image(tile, OUT / name, "etc1")
            tiles.append({"file": name, "x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0, "ox": x0 - mx0, "oy": y0 - my0,
                          "tex_width": tile.size[0], "tex_height": tile.size[1]})
    return {"units_per_pixel": units, "width": w, "height": h, "tiles": tiles}


def map_colours(db, arch, terrain, ltex_overrides=None, cache=None):
    """RGB map pixels in terrain row order, before north-up reversal and reduction."""
    h, n, c = terrain.h, terrain.n, terrain.c
    rows, cols = h.shape
    # Land texture colour per vertex (from the tile it sits in)
    cache = {} if cache is None else cache
    tiles = terrain.tiles
    ty = np.clip(np.arange(rows) // 4, 0, tiles.shape[0] - 1)
    tx = np.clip(np.arange(cols) // 4, 0, tiles.shape[1] - 1)
    palette = {v: texture_colour(arch, ltex_path(db, arch, v, ltex_overrides), cache) for v in np.unique(tiles)}
    base = np.zeros((rows, cols, 3))
    for v, col in palette.items():
        base[(tiles[ty][:, tx] == v)] = col
    shade = 0.55 + 0.6 * np.clip(n @ SUN, 0, 1)
    land = np.clip(base * c * 1.6 * shade[..., None], 0, 1)
    depth = np.clip(-h / 1500.0, 0, 1)[..., None]
    sea = np.array([0.16, 0.3, 0.42]) * (1 - 0.5 * depth) + np.array([0.05, 0.1, 0.2]) * 0.5 * depth
    return (np.where((h < 0)[..., None], sea * 0.8 + land * 0.2 * (1 - depth), land) * 255).astype(np.uint8)


def map_images(rgb):
    """Return the final base picture and optional 2x-detail picture, matching build_map."""
    img = Image.fromarray(rgb[::-1])       # north up
    units = QUAD
    finer = None
    while max(img.size) > MAX_SIZE:
        finer = (img, units)
        img = img.resize((img.size[0] // 2, img.size[1] // 2), Image.LANCZOS)
        units *= 2
    return img, units, finer


def build_map(db, arch, terrain, labels):
    """labels: [(text, world x, world y)]. Returns the game.json "map" entry."""
    rgb = map_colours(db, arch, terrain)
    img, units, finer = map_images(rgb)
    w, hgt = img.size
    canvas = pad_pot(img)
    OUT.mkdir(parents=True, exist_ok=True)
    # ETC1 (4 bits a pixel): the map stays in memory for the HUD minimap, 512 KB at most
    encode_image(canvas, OUT / "map.t3x", "etc1")
    entry = {"file": "map.t3x", "origin": [float(terrain.origin[0]), float(terrain.origin[1])],
            "units_per_pixel": units, "width": w, "height": hgt, "tex_width": canvas.size[0],
            "tex_height": canvas.size[1],
            "labels": [{"text": t, "x": x, "y": y} for t, x, y in labels]}
    if finer:
        entry["detail"] = build_detail(*finer)
    return entry


def write_map_patch(original, changed, name, gx, gy, terrain, units, out=None):
    """An opaque patch owns exactly one map cell at this zoom level."""
    size = int(CELL_SIZE / units)
    if not size:
        raise ValueError('World map cells are smaller than a pixel')
    cx, cy = gx - terrain.x0, gy - terrain.y0
    extra_y = original.height - terrain.ny * size
    owner = (cx * size, max(0, (terrain.ny - cy - 1) * size + extra_y - (1 if cy == terrain.ny - 1 else 0)),
             original.width if cx == terrain.nx - 1 else (cx + 1) * size,
             (terrain.ny - cy) * size + extra_y)
    bounds = ImageChops.difference(original.crop(owner), changed.crop(owner)).getbbox()
    if bounds is None:
        return None
    x0, y0 = owner[0] + bounds[0], owner[1] + bounds[1]
    x1, y1 = owner[0] + bounds[2], owner[1] + bounds[3]
    # Keep blocks inside their owner so neighbouring choices never overlap.
    x0, y0 = max(owner[0], (x0 // 4) * 4), max(owner[1], (y0 // 4) * 4)
    x1, y1 = min(owner[2], ((x1 + 3) // 4) * 4), min(owner[3], ((y1 + 3) // 4) * 4)
    canvas = pad_pot(changed.crop((x0, y0, x1, y1)))
    if max(canvas.size) > MAX_SIZE:
        raise ValueError(f'World map variant {name} exceeds a 3DS texture')
    destination = (OUT if out is None else out) / name
    destination.parent.mkdir(parents=True, exist_ok=True)
    encode_image(canvas, destination, 'etc1')
    return {'file': name, 'x': x0, 'y': y0, 'w': x1 - x0, 'h': y1 - y0,
            'tex_width': canvas.width, 'tex_height': canvas.height}


def build_variant_patches(db, arch, terrain, profiles):
    """Package changed map pixels for selected LAND geometry profiles.

    profiles: (gx, gy, profile index, LAND keys, LTEX keys, choices, LAND records, LTEX records).
    Each opaque overlay owns one map cell, so adjacent alternatives cannot overwrite
    each other's filtered border pixels.
    """
    base_rgb = map_colours(db, arch, terrain)
    base, base_units, detail = map_images(base_rgb)
    colour_cache = {}
    entries = []
    for gx, gy, profile_index, neighbors, textures, versions, overrides, ltex_overrides in profiles:
        local = terrain.with_records(gx, gy, db, overrides)
        local_rgb = map_colours(db, arch, local, ltex_overrides, colour_cache)
        vy, vx = (local.y0 - terrain.y0) * 64, (local.x0 - terrain.x0) * 64
        changed_rgb = base_rgb.copy()
        changed_rgb[vy:vy + local_rgb.shape[0], vx:vx + local_rgb.shape[1]] = local_rgb
        changed, _, fine = map_images(changed_rgb)
        safe = f"{gx}_{gy}_p{profile_index}".replace("-", "m")
        item = {"cell": f"{gx},{gy}", "neighbors": neighbors, "textures": textures,
                "versions": versions}
        if p := write_map_patch(base, changed, f"map_v_{safe}.t3x", gx, gy, terrain, base_units):
            item["base"] = p
        if detail and fine:
            if p := write_map_patch(detail[0], fine[0], f"map_v_{safe}_d.t3x", gx, gy, terrain, detail[1]):
                item["detail"] = p
        if "base" in item or "detail" in item:
            entries.append(item)
    return entries


def town_labels(db, towns):
    out = []
    requested = {}
    for name in towns:
        key = name.lower()
        requested[key] = min(name, requested.get(key, name))
    for key, t in sorted(requested.items()):
        cells = [xy for xy, rec in db["CELL"].items() if isinstance(xy, tuple) and (rec.id or "").lower() == t.lower()]
        if cells:
            out.append((t, (np.mean([x for x, _ in cells]) + 0.5) * CELL_SIZE,
                        (np.mean([y for _, y in cells]) + 0.5) * CELL_SIZE))
    return out
