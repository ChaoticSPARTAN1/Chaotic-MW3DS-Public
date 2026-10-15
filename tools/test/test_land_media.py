"""Joint terrain records/files match full selected worlds, maps and native bytes."""
import io
import itertools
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
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/convert'))
from distant import build_distant
from land_media import build_land_media, land_media_path
from mwfiles import Archives, Record
from terrain import Terrain, VERTS
import worldmap
from test_mesh_geometry import layers

SUN_DIR, SUN, AMBIENT = np.array([0., 0., 1.]), np.array([.4] * 3), np.array([.3] * 3)
EXE = ROOT / 'build/native/mw3ds-native.exe'


def land(height, tile, colour=(255, 255, 255), record=False):
    fields = {'VHGT': struct.pack('<f', height / 8) + bytes(VERTS * VERTS),
              'VCLR': bytes(colour) * (VERTS * VERTS), 'VTEX': struct.pack('<256H', *([tile] * 256))}
    return Record('LAND', 0, list(fields.items())) if record else fields


def picture(colour, format):
    output = io.BytesIO(); Image.new('RGB', (8, 8), colour).save(output, format=format)
    return output.getvalue()


def fixture(root, size):
    paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
    for path in paths: path.mkdir()
    layers(root, paths, [
        {'textures/base.tga': picture((200, 50, 30), 'TGA'),
         'textures/other.tga': picture((25, 55, 205), 'TGA'),
         'textures/added.tga': picture((205, 180, 40), 'TGA')}, {},
        {'textures/base.dds': picture((30, 180, 50), 'DDS'),
         'textures/other.dds': picture((180, 70, 190), 'DDS'),
         'textures/added.dds': picture((30, 165, 200), 'DDS')},
        {'textures/_land_default.dds': picture((90, 105, 160), 'DDS')}])
    center = size // 2
    changed, adjacent, additive = (center, center), (center + 1, center), (center - 1, center - 1)
    base, new = land(1000, 1), land(1800, 2, (180, 255, 180), record=True)
    next_base, next_new = land(1000, 1), land(700, 3, (255, 190, 240))
    added = land(1350, 3)
    db = {'LAND': {(x, y): land(1000, 1) for y in range(size) for x in range(size)},
          'LTEX': {0: 'base.tga', 1: 'other.tga', 2: 'added.tga'},
          'land_variants': {changed: [('', base), ('a', new)], adjacent: [('', next_base), ('d', next_new)],
                            additive: [('a', added)]},
          'ltex_variants': {1: [('', 'base.tga'), ('c', 'other.tga')], 2: [('c', 'added.tga')]}}
    db['LAND'].update({changed: new, adjacent: next_new, additive: added})
    archive = Archives(data_files=paths[0], overlays=paths[1:])
    return db, archive, paths


def selected_db(db, disabled):
    selected = {**db, 'LAND': dict(db['LAND']), 'LTEX': dict(db['LTEX'])}
    for table, history in (('LAND', 'land_variants'), ('LTEX', 'ltex_variants')):
        for key, chain in db[history].items():
            value = next((value for source, value in reversed(chain) if not source or source not in disabled), None)
            if value is None: selected[table].pop(key, None)
            else: selected[table][key] = value
    return selected


def write_rows(out, rows):
    for previous in out.glob('game_land_media_*.json'): previous.unlink()
    for index, start in enumerate(range(0, len(rows), 12)):
        (out / f'game_land_media_{index}.json').write_text(json.dumps({'land_media': rows[start:start + 12]}))


def native(out, center, disabled=(), textures=False, expected=0):
    env = os.environ.copy()
    env.update(MW3DS_DISTANT_FIXTURE=str(out), MW3DS_DISTANT_XY=f'{center},{center}',
               MW3DS_LAND_MEDIA_FIXTURE='1', MW3DS_DISABLED_ESP_IDS=','.join(sorted(disabled)), NATIVE_DRAW='0')
    if textures: env.update(MW3DS_LAND_MEDIA_TEXDATA='1', NATIVE_DRAW='all')
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
    assert result.returncode == expected, result.stdout + result.stderr
    if expected: return
    phases = [{'grid': {}, 'maps': [], 'files': {}, 'textures': []} for _ in range(3)]
    for line in result.stdout.splitlines():
        row = line.split('\t')
        if row[0] not in ('LANDGRID', 'LANDMAP', 'LANDSELECT', 'LANDMAPTEX'): continue
        phase = phases[int(row[1])]
        if row[0] == 'LANDGRID': phase['grid'][(int(row[2]), int(row[3]))] = int(row[4])
        elif row[0] == 'LANDMAP': phase['maps'].append(row[2:])
        elif row[0] == 'LANDSELECT': phase['files'][row[2]] = row[3]
        else: phase['textures'].append(row[2:])
    assert phases[0] == phases[2] and len(phases[1]['grid']) == 9, phases
    return phases


def map_metadata(terrain, images):
    base, units, detail = images
    entry = {'file': 'map.t3x', 'origin': terrain.origin.tolist(), 'units_per_pixel': units,
             'width': base.width, 'height': base.height, 'tex_width': worldmap.pad_pot(base).width,
             'tex_height': worldmap.pad_pot(base).height, 'labels': []}
    if detail:
        entry['detail'] = {'width': detail[0].width, 'height': detail[0].height,
                           'units_per_pixel': detail[1], 'tiles': []}
    return entry


def assert_maps(images, target, captured, maps, label):
    for detail in range(2):
        if detail and images[2] is None: continue
        before = images[2][0] if detail else images[0]
        after = target[2][0] if detail else target[0]
        reconstructed = before.copy(); occupied = np.zeros((before.height, before.width), dtype=bool)
        for row in maps:
            _, level, file, x, y, w, h, tw, th = row
            if int(level) != detail: continue
            x, y, w, h = map(int, (x, y, w, h))
            assert not occupied[y:y+h, x:x+w].any(), (label, row)
            occupied[y:y+h, x:x+w] = True
            reconstructed.paste(captured[file].crop((0, 0, w, h)), (x, y))
        assert np.array_equal(np.asarray(reconstructed), np.asarray(after)), (label, detail)


def check(size, real=False):
    with tempfile.TemporaryDirectory(prefix='mw3ds-land-media-') as temporary:
        root = Path(temporary).resolve()
        db, archive, paths = fixture(root, size)
        terrain = Terrain(db, 0, 0, size - 1, size - 1)
        out = root / 'pack'; out.mkdir()
        images = worldmap.map_images(worldmap.map_colours(db, archive, terrain))
        captured, encoder = {}, worldmap.encode_image
        def encode(image, path, format):
            captured[path.name] = image.copy()
            if real: encoder(image, path, format)
            else: image.save(path, format='PNG')
        with patch.object(worldmap, 'encode_image', encode):
            rows = build_land_media(db, archive, terrain, SUN_DIR, SUN, AMBIENT, out)
        assert rows and any(asset['id'].endswith('.dds') for row in rows for asset in row['assets'])
        assert archive._dependency_scopes == [] and archive._version_choices == {}
        center = size // 2
        game = {'cell': 'Test', 'chargen': False, 'map': map_metadata(terrain, images),
                'cells': [{'name': 'Test', 'file': 'ext_test', 'interior': False, 'grid': [center, center]}]}
        (out / 'game.json').write_text(json.dumps(game)); write_rows(out, rows)
        build_distant(db, archive, terrain, SUN_DIR, SUN, AMBIENT, out / 'distant.bin', statics=False)
        outcomes, chosen = [], None
        for mask in range(16):
            disabled = {source for bit, source in enumerate(('a', 'b', 'c', 'd')) if mask & (1 << bit)}
            actual = native(out, center, disabled, textures=real)[1]
            view = selected_db(db, disabled); assets = archive.with_disabled(disabled)
            full = Terrain(view, 0, 0, size - 1, size - 1)
            expected_out = root / f'expected-{mask}'; expected_out.mkdir()
            build_distant(view, assets, full, SUN_DIR, SUN, AMBIENT, expected_out / 'distant.bin', statics=False)
            (expected_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False, 'cells': game['cells']}))
            expected = native(expected_out, center)[0]
            assert actual['grid'] == expected['grid'], (size, mask, actual['grid'], expected['grid'])
            target = worldmap.map_images(worldmap.map_colours(view, assets, full))
            assert_maps(images, target, captured, actual['maps'], (size, mask))
            if real:
                assert len(actual['textures']) == len(actual['maps'])
                assert all(int(row[-1]) != 2166136261 for row in actual['textures'])
            outcomes.append(actual['grid'])
            if disabled == {'b'}: chosen = actual
        assert len({tuple(sorted(value.items())) for value in outcomes}) >= 5
        assert chosen and chosen['files'] and chosen['maps']
        if size == 3 and not real:
            for mutation in ('duplicate', 'missing', 'version', 'bounds', 'crc', 'escape'):
                broken = json.loads(json.dumps(rows))
                if mutation == 'duplicate': broken.append(broken[0])
                elif mutation == 'missing': broken[0]['profiles'] = []
                elif mutation == 'version': broken[0]['profiles'][0]['versions'][0] = 0.5
                else:
                    for row in broken:
                        for profile in row['profiles']:
                            if mutation == 'escape' and profile['distant']: profile['distant'] = '../escape.bin'
                            for field in ('base', 'detail'):
                                if (image := profile[field]) and mutation in ('bounds', 'crc'):
                                    image['w' if mutation == 'bounds' else 'crc'] = -1
                write_rows(out, broken); native(out, center, {'b'}, expected=2)
            write_rows(out, rows)
            file = land_media_path(out, next(iter(chosen['files'].values()))); content = file.read_bytes()
            file.write_bytes(content[:-1]); native(out, center, {'b'}, expected=2)
            corrupt = bytearray(content); corrupt[-1] ^= 1
            file.write_bytes(corrupt); native(out, center, {'b'}, expected=2)
            stale = bytearray(content); stale[28] ^= 1
            struct.pack_into('<I', stale, 24, zlib.crc32(stale[28:]))
            file.write_bytes(stale); native(out, center, {'b'}, expected=2)
            file.write_bytes(content)
            map_file = land_media_path(out, chosen['maps'][0][2]); content = map_file.read_bytes()
            map_file.unlink(); native(out, center, {'b'}, expected=2)
            map_file.write_bytes(content + b'corrupt'); native(out, center, {'b'}, expected=2)
            map_file.write_bytes(content); native(out, center, {'b'})
            source = paths[2] / 'textures/base.dds'; content = source.read_bytes(); source.write_bytes(b'corrupt')
            try:
                with patch.object(worldmap, 'encode_image', encode):
                    build_land_media(db, archive, terrain, SUN_DIR, SUN, AMBIENT, out)
            except ValueError: pass
            else: raise AssertionError('Corrupt owned terrain texture accepted')
            finally: source.write_bytes(content)
            assert archive._dependency_scopes == [] and archive._version_choices == {}
        print(f'Baked terrain/map sources {size}x{size}, {"actual ETC1" if real else "pixel oracle"}: sixteen LAND/LTEX/binary masks match full native grid and both map zoom levels; additive/shared/fallback choices and three reloads PASS', flush=True)


def selected_profile():
    import configparser
    from convert_cell import EXTERIOR_SUN_DIR
    from mwfiles import load_db
    stage = ROOT / 'build/actor-clean-source-stage'
    db = load_db(stage / 'Data Files/Morrowind.esm')
    archive = Archives(overlays=json.loads((stage / 'asset-overlays.json').read_text()))
    ini = configparser.ConfigParser(interpolation=None, strict=False); ini.read(stage / 'Morrowind.ini', encoding='cp1252')
    sun, ambient = (np.array([int(value) for value in ini['Weather Clear'][key].split(',')[:3]]) / 255
                    for key in ('Sun Day Color', 'Ambient Day Color'))
    xy = -7, -10
    terrain = Terrain(db, xy[0] - 1, xy[1] - 1, xy[0] + 1, xy[1] + 1)
    images = worldmap.map_images(worldmap.map_colours(db, archive, terrain))
    with tempfile.TemporaryDirectory(prefix='mw3ds-land-media-selected-') as temporary:
        out = Path(temporary).resolve(); captured, encoder = {}, worldmap.encode_image
        def encode(image, path, format):
            captured[path.name] = image.copy(); encoder(image, path, format)
        with patch.object(worldmap, 'encode_image', encode):
            rows = build_land_media(db, archive, terrain, EXTERIOR_SUN_DIR, sun, ambient, out)
        assert rows and any(profile['distant'] for row in rows for profile in row['profiles'])
        providers = sorted({source for row in rows for asset in row['assets'] for version in asset['versions']
                            for source in version['sources'] if source})
        assert len(providers) <= 6, providers
        game = {'cell': 'Test', 'chargen': False, 'map': map_metadata(terrain, images),
                'cells': [{'name': 'Test', 'file': 'ext_test', 'interior': False, 'grid': list(xy)}]}
        (out / 'game.json').write_text(json.dumps(game)); write_rows(out, rows)
        build_distant(db, archive, terrain, EXTERIOR_SUN_DIR, sun, ambient, out / 'distant.bin', statics=False)
        outcomes = []
        for bits in itertools.product((False, True), repeat=len(providers)):
            disabled = {source for source, off in zip(providers, bits) if off}
            # The runtime helper expects one center coordinate for synthetic worlds;
            # supply the actual private cell through the same environment interface.
            env = os.environ.copy()
            env.update(MW3DS_DISTANT_FIXTURE=str(out), MW3DS_DISTANT_XY=f'{xy[0]},{xy[1]}',
                       MW3DS_LAND_MEDIA_FIXTURE='1', MW3DS_DISABLED_ESP_IDS=','.join(disabled),
                       MW3DS_LAND_MEDIA_TEXDATA='1', NATIVE_DRAW='all')
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, result.stdout + result.stderr
            grids = [{}, {}, {}]; maps = [[], [], []]
            for line in result.stdout.splitlines():
                row = line.split('\t')
                if row[0] == 'LANDGRID': grids[int(row[1])][(int(row[2]), int(row[3]))] = int(row[4])
                elif row[0] == 'LANDMAP': maps[int(row[1])].append(row[2:])
            assert grids[0] == grids[2] and maps[0] == maps[2]
            view = selected_db(db, disabled); assets = archive.with_disabled(disabled)
            full = Terrain(view, terrain.x0, terrain.y0, terrain.x0 + terrain.nx - 1, terrain.y0 + terrain.ny - 1)
            target = worldmap.map_images(worldmap.map_colours(view, assets, full))
            assert_maps(images, target, captured, maps[1], ('selected', disabled))
            expected_out = out / ('expected-' + ''.join('1' if bit else '0' for bit in bits)); expected_out.mkdir()
            build_distant(view, assets, full, EXTERIOR_SUN_DIR, sun, ambient, expected_out / 'distant.bin', statics=False)
            (expected_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False, 'cells': game['cells']}))
            env['MW3DS_DISTANT_FIXTURE'] = str(expected_out); env['MW3DS_DISABLED_ESP_IDS'] = ''
            reference = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
            assert reference.returncode == 0, reference.stdout + reference.stderr
            expected = {(int(row[2]), int(row[3])): int(row[4]) for line in reference.stdout.splitlines()
                        if (row := line.split('\t'))[0] == 'LANDGRID' and row[1] == '0'}
            assert grids[1] == expected, (disabled, grids[1], expected)
            outcomes.append(grids[1])
        assert len({tuple(sorted(value.items())) for value in outcomes}) >= 2
        assert archive._dependency_scopes == [] and archive._version_choices == {}
    print(f'Clean-master 17-ESP Firemoth: all {1 << len(providers)} reachable provider masks match independent native grids and map pixels, actual ETC1 loads and exact reload restoration PASS', flush=True)


if __name__ == '__main__':
    check(3)
    if '--quick' not in sys.argv:
        check(17)
        check(3, real=True)
    if '--selected' in sys.argv: selected_profile()
