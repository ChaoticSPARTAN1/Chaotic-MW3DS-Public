"""Joint LAND/LTEX records and file sources for baked terrain and map colours."""
import hashlib
import struct
import zlib

import numpy as np

from actor_media import build_actor_media
from distant import DISTANT_STEP, distant_cell_samples
from terrain import VERTS, land_textures
from textures import shard_dir
from worldmap import map_colours, map_images, write_map_patch

IMAGE_SUFFIXES = ('.dds', '.tga', '.bmp', '.png', '.jpg', '.jpeg', '.gif', '.pcx')
PATCH_MAGIC = b'MWLP'


def land_media_path(out, filename):
    return out / 'land' / shard_dir(filename) / filename


class LandVersion:
    def __init__(self, source, value):
        self.sources, self.value = [source], value

    def active(self, disabled):
        return any(not source or source not in disabled for source in self.sources)

    def read(self):
        value = (self.value if isinstance(self.value, str) or self.value is None else
                 tuple((key, self.value.get(key)) for key in ('VHGT', 'VNML', 'VCLR', 'VTEX')))
        return repr(value).encode()


class LandInputs:
    def __init__(self, db, archive, terrain, gx, gy):
        self.archive, self.records, self.land, self.ltex = archive, {}, {}, {}
        local = terrain.with_records(gx, gy, db, {})
        values = {int(value) for value in np.unique(local.tiles)}
        for y in range(local.y0, local.y0 + local.ny):
            for x in range(local.x0, local.x0 + local.nx):
                xy = x, y
                chain = db.get('land_variants', {}).get(xy)
                if not chain: continue
                path = f'records/0_land/{x},{y}.record'
                self.land[path] = xy
                self.records[path] = [LandVersion(source, value) for source, value in chain]
                for _, record in chain: values.update(int(value) for value in np.unique(land_textures(record)))
        for value in sorted(values):
            if not value or (index := value - 1) not in db.get('ltex_variants', {}): continue
            path = f'records/1_ltex/{index}.record'
            self.ltex[path] = index
            self.records[path] = [LandVersion(source, value) for source, value in db['ltex_variants'][index]]

    def versions(self, path):
        return self.records[path] if path in self.records else self.archive.versions(path)


def write_land_patch(out, filename, gx, gy, base, selected):
    per = (VERTS - 1) // DISTANT_STEP
    expected = (per + 1) ** 2 * 5
    if len(base) != expected or len(selected) != expected:
        raise ValueError(f'Incorrect distant sample payload at {gx},{gy}')
    payload = base + selected
    destination = land_media_path(out, filename)
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(struct.pack('<4sIiiIII', PATCH_MAGIC, 1, gx, gy, per, expected,
                                       zlib.crc32(payload)) + payload)


def build_land_media(db, archive, terrain, sun_dir, sun, ambient, out):
    """One selected profile per cell; overlays own non-overlapping map pixels."""
    for pattern in ('distant_land_v_*.bin', 'map_v_media_*.t3x'):
        for search in (pattern, 'land/*/' + pattern):
            for previous in out.glob(search): previous.unlink()
    owned_images = any(path.endswith(IMAGE_SUFFIXES) for path in archive.owned_names())
    base_rgb = map_colours(db, archive, terrain)
    base_map, base_units, detail = map_images(base_rgb)
    colour_cache, result = {}, []
    for gy in range(terrain.y0, terrain.y0 + terrain.ny):
        for gx in range(terrain.x0, terrain.x0 + terrain.nx):
            inputs = LandInputs(db, archive, terrain, gx, gy)
            if not owned_images and not any(chain[0].sources != [''] or len({version.read() for version in chain}) > 1
                                             for chain in inputs.records.values()):
                continue
            baseline = distant_cell_samples(db, archive, terrain, gx, gy, sun_dir, sun, ambient,
                                             colour_cache=colour_cache)
            encoded = {}

            def convert(choices, key):
                selected = {path: choices.get(path, chain[-1]) for path, chain in inputs.records.items()}
                overrides = {xy: selected[path].value if selected[path] is not None else None
                             for path, xy in inputs.land.items()}
                texture_overrides = {index: selected[path].value if selected[path] is not None else None
                                     for path, index in inputs.ltex.items()}
                binary = {path: version for path, version in choices.items() if path not in inputs.records}
                view = archive.with_versions(binary) if binary else archive
                local = terrain.with_records(gx, gy, db, overrides)
                with view.capture_dependencies() as dependencies:
                    samples = distant_cell_samples(db, view, local, gx, gy, sun_dir, sun, ambient,
                                                   ltex_overrides=texture_overrides, colour_cache=colour_cache)
                    local_rgb = map_colours(db, view, local, texture_overrides, colour_cache)
                dependencies.update({path: '' for path in inputs.records})
                digest = hashlib.sha256(samples + local_rgb.tobytes()).hexdigest()[:20]
                if digest in encoded: return dict(encoded[digest]), dependencies
                vy, vx = (local.y0 - terrain.y0) * 64, (local.x0 - terrain.x0) * 64
                changed_rgb = base_rgb.copy()
                changed_rgb[vy:vy + local_rgb.shape[0], vx:vx + local_rgb.shape[1]] = local_rgb
                changed_map, _, fine = map_images(changed_rgb)
                safe = f'{gx}_{gy}_{digest}'.replace('-', 'm')
                media = {'distant': None, 'base': None, 'detail': None}
                if samples != baseline:
                    media['distant'] = f'distant_land_v_{safe}.bin'
                    write_land_patch(out, media['distant'], gx, gy, baseline, samples)
                base_name = f'map_v_media_{safe}.t3x'
                media['base'] = write_map_patch(base_map, changed_map, base_name,
                                                gx, gy, terrain, base_units, land_media_path(out, base_name).parent)
                if detail and fine:
                    detail_name = f'map_v_media_{safe}_d.t3x'
                    media['detail'] = write_map_patch(detail[0], fine[0], detail_name,
                                                      gx, gy, terrain, detail[1], land_media_path(out, detail_name).parent)
                for image in (media['base'], media['detail']):
                    if image is not None:
                        image['crc'] = zlib.crc32(land_media_path(out, image['file']).read_bytes())
                if not choices and any(media.values()):
                    raise ValueError(f'Baseline terrain/map media changed while collecting {gx},{gy}')
                encoded[digest] = media
                return dict(media), dependencies

            row = build_actor_media(inputs, f'{gx},{gy}', 0, convert, suffixes=('.record', *IMAGE_SUFFIXES), max_assets=1024)
            if row and any(profile.get('distant') or profile.get('base') or profile.get('detail') for profile in row['profiles']):
                row.pop('version'); result.append(row)
    if len(result) > 4096:
        raise ValueError('Too many baked terrain/map source cells')
    return result
