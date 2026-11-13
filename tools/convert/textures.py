"""Texture conversion sized for the 3DS top screen.

The top screen is 400x240 with a 60 degree vertical field of view, so at a close
viewing distance of CLOSE_DISTANCE units one screen pixel covers PIXEL_WORLD units.
Each use of a texture tells us how many world units one texture repeat spans
(texel density); a texture never needs more texels than the pixels it can fill
at that distance. Sizes are the next power of two above that, between MIN_SIZE and
the level's maximum, and never above the source. Mipmaps cover farther views.

Output: out/data/textures/<name>.t3x (ETC1, or ETC1A4 when alpha matters), mipmapped.
Sizes chosen per run are cached in out/texture_cache.json so unchanged textures
are not re-encoded, and .t3x files no level cell uses any more are removed.
"""
import io
import hashlib
import json
import zlib
import math
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from atomic_output import write_json
import envfile  # noqa: F401  (loads .env)

# Converted data goes here (MW3DS_OUT overrides it, e.g. out/world for a whole-island trial run)
OUT = Path(os.environ.get("MW3DS_OUT") or Path(__file__).resolve().parents[2] / "out" / "data")
CACHE = Path(__file__).resolve().parents[2] / "out" / "texture_cache.json"

SCREEN_HEIGHT = 240
FOV_Y = math.radians(60.0)
CLOSE_DISTANCE = 96.0          # arm's length: items on a table, a face in dialogue
PIXEL_WORLD = CLOSE_DISTANCE * 2 * math.tan(FOV_Y / 2) / SCREEN_HEIGHT
MIN_SIZE = 32


def tex3ds_path():
    for cand in (os.environ.get("TEX3DS"), os.path.join(os.environ.get("MW3DS_MSYS2_DIR", ""), "opt", "devkitpro", "tools", "bin", "tex3ds.exe"),
                 "/opt/devkitpro/tools/bin/tex3ds", shutil.which("tex3ds")):
        if cand and Path(cand).exists():
            return cand
    raise SystemExit("tex3ds not found (set TEX3DS to its path)")


def shard_dir(name):
    """Subfolder (of 64) a data file lives in: the 3DS's SD file system scans a whole folder to
    create or open a file, so thousands in one folder crawl (source/datapath.h computes the same)."""
    return "%02x" % (zlib.crc32(name.encode("latin-1")) & 63)


def tex_path(name):
    """out/data/tex/<shard>/<name>"""
    return OUT / "tex" / shard_dir(name) / name


def migrate_flat(old_dir, new_dir, pattern):
    """Moves files of an older, unsharded layout into their shard folders (no re-encoding)."""
    if not old_dir.exists():
        return
    for p in old_dir.glob(pattern):
        dest = new_dir / shard_dir(p.name) / p.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.exists():
            p.unlink()
        else:
            p.rename(dest)
    try:
        old_dir.rmdir()
    except OSError:
        pass


def texture_out_name(path):
    stem = path[len("textures\\"):] if path.startswith("textures\\") else path
    stem = re.sub(r"\.[^.]+$", "", stem)
    return re.sub(r"[^a-z0-9_]", "_", stem.lower()) + ".t3x"


def world_per_repeat(pos, uv, tris):
    """World units covered by one UV unit, from the more stretched part of a shape
    (area-weighted 75th percentile over its triangles); 0 when UVs are degenerate."""
    t = np.asarray(tris).reshape(-1, 3)
    if not len(t):
        return 0.0
    p, q = pos[t], uv[t]
    wa = 0.5 * np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
    ua = 0.5 * np.abs((q[:, 1, 0] - q[:, 0, 0]) * (q[:, 2, 1] - q[:, 0, 1])
                      - (q[:, 2, 0] - q[:, 0, 0]) * (q[:, 1, 1] - q[:, 0, 1]))
    ok = (ua > 1e-10) & (wa > 1e-4)
    if not ok.any():
        return 0.0
    ratio, weight = np.sqrt(wa[ok] / ua[ok]), wa[ok]
    order = np.argsort(ratio)
    cum = np.cumsum(weight[order])
    return float(ratio[order][np.searchsorted(cum, 0.75 * cum[-1])])


def texels_needed(world_units):
    """Texels one repeat needs so it is never magnified at CLOSE_DISTANCE."""
    return world_units / PIXEL_WORLD


def pow2_ceil(v):
    return 1 << max(0, math.ceil(math.log2(max(v, 1.0))))


class TextureSet:
    """Collects every texture the level's cells use, then encodes each once at the
    largest size any use needs."""

    def __init__(self, arch, max_size=256, force=False):
        self.arch, self.max_size, self.force = arch, max_size, force
        self.req = {}                  # source path -> {"px": texels, "alpha": bool}
        self.log = None                # a list: requests are also recorded there (a cell's, for the cell cache)

    def request(self, path, texels, alpha):
        """Returns the output name the cell file refers to."""
        if self.log is not None:
            self.log.append((path, float(texels), bool(alpha)))
        r = self.req.setdefault(path, {"px": 0.0, "alpha": False})
        r["px"] = max(r["px"], texels)
        r["alpha"] = r["alpha"] or bool(alpha)
        return texture_out_name(path)

    def request_shape(self, s, alpha):
        return self.request(s["tex"], texels_needed(world_per_repeat(s["pos"], s["uv"], s["tris"])), alpha)

    def limit(self, texels):
        return max(MIN_SIZE, min(self.max_size, pow2_ceil(texels)))

    def encode(self, modular=False):
        try:
            cache = json.loads(CACHE.read_text(encoding='utf-8')) if not self.force else {}
            if not isinstance(cache, dict): cache = {}
        except (FileNotFoundError, ValueError):
            cache = {}
        tex3ds = None
        migrate_flat(OUT / "textures", OUT / "tex", "*.t3x")
        (OUT / "tex").mkdir(parents=True, exist_ok=True)
        stats = {"count": 0, "encoded": 0, "bytes": 0, "full_bytes": 0, "failed": [], "variants": []}
        wanted = set()
        logical_paths = {}
        logical_sizes = {}
        output_signatures = {}
        def encode_source(path, source_data, name, limit, alpha):
            nonlocal tex3ds
            source_hash = hashlib.sha256(source_data).hexdigest()
            signature = (source_hash, limit, alpha)
            if name in output_signatures and output_signatures[name] != signature:
                raise ValueError(f"Texture output collision: {name}")
            output_signatures[name] = signature
            wanted.add(name)
            entry = cache.get(name)
            output = tex_path(name)
            output_bytes = entry.get("output_bytes") if isinstance(entry, dict) else None
            if not (isinstance(entry, dict) and entry.get("src") == path and entry.get("limit") == limit
                    and entry.get("src_hash") == source_hash and entry.get("want_alpha") == alpha
                    and isinstance(output_bytes, int) and output_bytes >= 8
                    and output.is_file() and output.stat().st_size == output_bytes):
                img = Image.open(io.BytesIO(source_data))
                img.load()
                tex3ds = tex3ds or tex3ds_path()
                output.parent.mkdir(parents=True, exist_ok=True)
                entry = encode_one(tex3ds, img.convert("RGBA"), output, limit, alpha)
                entry.update({"src": path, "src_hash": source_hash, "limit": limit, "want_alpha": alpha,
                              "output_bytes": output.stat().st_size})
                cache[name] = entry
                stats["encoded"] += 1
            return entry
        items = sorted(self.req.items())
        print(f"textures: checking {len(items)} (new or resized ones are encoded with tex3ds; the first run takes a while)",
              flush=True)
        for i, (path, r) in enumerate(items):
            if i and i % 50 == 0:
                print(f"  textures {i}/{len(items)}, {stats['encoded']} encoded", flush=True)
            name = texture_out_name(path)
            if modular and len(name) > 192:
                raise ValueError(f"Modular texture filename is too long: {name}")
            if modular and name in logical_paths and logical_paths[name] != path:
                raise ValueError(f"Two source textures share output name {name}: {logical_paths[name]}, {path}")
            logical_paths[name] = path
            limit = self.limit(r["px"])
            versions = self.arch.versions(path) if modular else []
            owned = any(any(source for source in version.sources) for version in versions)
            try:
                source_data = self.arch.read(path)
            except FileNotFoundError as e:  # missing source: existing untextured fallback
                if owned:
                    raise RuntimeError(f"Cannot package selected texture source {path}: {e}") from e
                stats["failed"].append(f"{path}: {e}")
                # A disappeared source must not keep a previous run's texture.
                tex_path(name).unlink(missing_ok=True)
                cache.pop(name, None)
                wanted.discard(name)
                continue
            source_hash = hashlib.sha256(source_data).hexdigest()
            try:
                entry = encode_source(path, source_data, name, limit, r["alpha"])
            except Exception as e:
                raise RuntimeError(f"Texture conversion failed for {path}; no pack was completed: {e}") from e
            maximum_bytes = etc_bytes(entry["size"], entry["alpha"])
            if modular:
                if owned:
                    packaged = []
                    for version in versions:
                        data = version.read()
                        digest = hashlib.sha256(data).hexdigest()
                        signature = hashlib.sha256(f"{digest}:{limit}:{r['alpha']}".encode()).hexdigest()
                        file = name if digest == source_hash else f"vtex_{signature}.t3x"
                        try:
                            alternative = encode_source(path, data, file, limit, r["alpha"])
                        except Exception as error:
                            raise RuntimeError(f"Cannot package texture source {path} {version.sources}: {error}") from error
                        maximum_bytes = max(maximum_bytes, etc_bytes(alternative["size"], alternative["alpha"]))
                        packaged.append({"sources": list(version.sources), "file": file})
                    stats["variants"].append({"id": name, "versions": packaged})
            logical_sizes[name] = maximum_bytes
            stats["count"] += 1
            stats["bytes"] += etc_bytes(entry["size"], entry["alpha"])
            stats["full_bytes"] += etc_bytes(entry["source_pot"], entry["alpha"], cap=self.max_size)
        for p in (OUT / "tex").rglob("*.t3x"):
            if p.name not in wanted:
                p.unlink()
                cache.pop(p.name, None)
        write_json(CACHE, cache, indent=0, sort_keys=True)
        stats["sizes"] = {name: etc_bytes(e["size"], e["alpha"]) for name, e in cache.items() if name in wanted}
        stats["sizes"].update(logical_sizes)
        return stats


def encode_image(img, out, fmt="etc1"):
    """Encodes a PIL image (power-of-two sides) as-is, without mipmaps (map pictures)."""
    encode_atomic(tex3ds_path(), img, out, ["-f", fmt])


def encode_atomic(tool, img, out, flags):
    out = Path(out)
    with tempfile.TemporaryDirectory(prefix='.tex3ds-', dir=out.parent) as tmp:
        png = Path(tmp) / "in.png"
        result = Path(tmp) / "encoded.t3x"
        img.save(png)
        for attempt in range(2):
            result.unlink(missing_ok=True)
            try:
                subprocess.run([tool, *flags, "-o", str(result), str(png)], check=True, capture_output=True)
                if not result.is_file() or result.stat().st_size < 8:
                    raise ValueError("tex3ds produced an empty or truncated texture")
                result.replace(out)
                return
            except (subprocess.CalledProcessError, OSError, ValueError):
                if attempt: raise


def etc_bytes(size, alpha, cap=None):
    w, h = size
    while cap and max(w, h) > cap:
        w, h = max(8, w // 2), max(8, h // 2)
    return int(w * h * (1.0 if alpha else 0.5) * 4 / 3)    # 4 or 8 bpp, plus mipmaps


def encode_one(tex3ds, img, out, limit, want_alpha):
    w, h = img.size
    pot = lambda v: 1 << max(3, round(math.log2(max(v, 1))))
    sw, sh = pot(w), pot(h)
    tw, th = sw, sh
    while max(tw, th) > limit:
        tw, th = max(8, tw // 2), max(8, th // 2)
    if (tw, th) != (w, h):
        img = img.resize((tw, th), Image.LANCZOS)
    has_alpha = want_alpha and img.getextrema()[3][0] < 255
    encode_atomic(tex3ds, img, out, ["-f", "etc1a4" if has_alpha else "etc1", "-m", "triangle"])
    return {"size": [tw, th], "source_pot": [sw, sh], "alpha": has_alpha}
