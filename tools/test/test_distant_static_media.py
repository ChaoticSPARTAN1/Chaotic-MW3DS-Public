"""Actual distant landmark geometry and baked colours across joint ESP inputs."""
import base64
import configparser
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from distant import distant_statics, static_record
from distant_static_variants import build_static_variants
from mwfiles import Archives, Record, cell_refs
from nif import Nif
from test_distant_static_variants import run, write_baseline
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]


def image_bytes(colour, format):
    buffer = io.BytesIO()
    Image.new('RGB', (8, 8), colour).save(buffer, format=format)
    return buffer.getvalue()


def renamed_mesh(data, names):
    for block in Nif(data).blocks:
        if block.get('type') != 'NiSourceTexture' or not block.get('file'):
            continue
        old = block['file'].encode('latin-1')
        new = ('f' + (hashlib.sha256(old.lower()).hexdigest() * 3)[:len(old) - 5] + '.tga').encode()
        assert len(old) == len(new) and len(old) > 5
        needle = struct.pack('<I', len(old)) + old
        assert data.count(needle) == 1
        data = data.replace(needle, struct.pack('<I', len(new)) + new)
        names.add('textures/' + new.decode())
    return data


def object_record(key, model):
    return Record('STAT', 0, [('NAME', key.encode() + b'\0'), ('MODL', model.encode() + b'\0')])


def placement(key, refnum, x):
    return [('FRMR', struct.pack('<I', refnum)), ('NAME', key.encode() + b'\0'),
            ('DATA', struct.pack('<6f', x, 20, 10, 0, 0, 0))]


def native_data(result):
    assert result.returncode == 0, result.stdout + result.stderr
    phases = [tuple(map(int, line.split('\t')[2:])) for line in result.stdout.splitlines()
              if line.startswith('DISTANTSTATICDATA\t')]
    assert len(phases) == 3 and phases[0] == phases[2], result.stdout
    return phases


def main():
    original = Archives()
    names = set()
    core = renamed_mesh(original.read('meshes/x/ex_hlaalu_b_01.nif'), names)
    other = renamed_mesh(original.read('meshes/x/ex_hlaalu_b_02.nif'), names)
    with tempfile.TemporaryDirectory(prefix='mw3ds-distant-assets-') as temporary:
        root = Path(temporary).resolve()
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        base_files = {'meshes/tower.nif': core, 'meshes/new_tower.nif': other,
                      **{name: image_bytes((220, 30, 20), 'TGA') for name in names}}
        overlay_files = {name[:-4] + '.dds': image_bytes((15, 190, 35), 'DDS') for name in names}
        layers(root, paths, [base_files, {'meshes/tower.nif': other}, overlay_files,
                            {'meshes/shared.nif': core}])
        archive = Archives(data_files=paths[0], overlays=paths[1:])
        old, new = object_record('tower', 'tower.nif'), object_record('tower', 'new_tower.nif')
        tower, shared = placement('tower', 1, 20), placement('shared', 2, 5000)
        cell = Record('CELL', 0, [('NAME', b'Balmora\0'), *tower, *shared])
        db = {'CELL': {(0, 0): cell}, 'objects': {'tower': new, 'shared': object_record('shared', 'shared.nif')},
              'object_variants': {'tower': [('', old), ('c', new)]}}
        reference = {'id': 'g:0:0:00000001', 'versions': [{'source': 'd', 'cell': [0, 0], 'deleted': False,
                      'subs': [[tag, base64.b64encode(data).decode()] for tag, data in tower]}]}
        sun_dir, sun, ambient = np.array([0.4, 0.4, 0.8]), np.array([0.8] * 3), np.array([0.2] * 3)
        out = root / 'pack'; out.mkdir()
        baseline_mesh = distant_statics(db, archive, sun_dir, sun, ambient)[(0, 0)]
        baseline_record = static_record((0, 0), baseline_mesh)
        assert baseline_record
        write_baseline(out, baseline_record)
        rows = build_static_variants(db, archive, sun_dir, sun, ambient, [reference], out)
        assert len(rows) == 1 and len(rows[0]['profiles']) == 16, rows
        assert any(asset['id'].endswith('tower.nif') for asset in rows[0]['assets'])
        assert any(asset['id'].endswith('.dds') for asset in rows[0]['assets'])
        assert archive._dependency_scopes == [] and archive._version_choices == {}
        game = {'cell': 'Test', 'chargen': False,
                'cells': [{'name': 'Test', 'file': 'ext_0_0', 'interior': False, 'grid': [0, 0]}],
                'distant_static_variants': rows}
        game_file = out / 'game.json'; game_file.write_text(json.dumps(game))
        outcomes = []
        for mask in range(16):
            disabled = {name for bit, name in enumerate(('a', 'b', 'c', 'd')) if mask & (1 << bit)}
            phases = native_data(run(out, ','.join(sorted(disabled))))
            selected_objects = {**db['objects'], 'tower': old if 'c' in disabled else new}
            selected_refs = [ref for ref in cell_refs(cell) if ref['refnum'] != 1 or 'd' not in disabled]
            independent = distant_statics(db, archive.with_disabled(disabled), sun_dir, sun, ambient,
                                         refs_by_cell={(0, 0): selected_refs}, objects=selected_objects).get((0, 0))
            expected_record = static_record((0, 0), independent)
            expected_out = root / f'expected-{mask}'; expected_out.mkdir()
            # An absent landmark uses an empty sidecar record at this grid cell.
            if expected_record:
                write_baseline(expected_out, expected_record)
            else:
                write_baseline(expected_out, baseline_record)
            expected_game = {'cell': 'Test', 'chargen': False, 'cells': game['cells']}
            if not expected_record:
                expected_game['distant_static_variants'] = [{
                    'id': '0,0', 'assets': [{'id': 'fixed', 'versions': [{'sources': ['']}]}],
                    'profiles': [{'versions': [0], 'file': ''}]}]
            (expected_out / 'game.json').write_text(json.dumps(expected_game))
            expected = native_data(run(expected_out, ''))[0]
            assert phases[1] == expected, (mask, phases, expected)
            outcomes.append(phases[1])
        assert len(set(outcomes)) >= 5, outcomes
        assert outcomes[0][2] != outcomes[2][2], 'DDS removal must reveal the red TGA in baked vertex colours'
        assert outcomes[4] != outcomes[5], 'Earlier object record must still follow independent same-path mesh source'
        assert outcomes[11][0:2] == (0, 0), 'Absent placement and shared ownership must remove both landmarks'
        saved = game_file.read_text()
        for mutation in ('duplicate', 'missing', 'version', 'escape', 'providers'):
            broken = json.loads(json.dumps(game))
            row = broken['distant_static_variants'][0]
            if mutation == 'duplicate': row['profiles'].append(row['profiles'][0])
            elif mutation == 'missing': row['profiles'] = []
            elif mutation == 'version': row['profiles'][0]['versions'][0] = 0.5
            elif mutation == 'escape': row['profiles'][0]['file'] = '../escape.bin'
            else: row['assets'][0]['versions'][0]['sources'] = [7]
            game_file.write_text(json.dumps(broken))
            result = run(out, '')
            assert result.returncode == 2, (mutation, result.stdout, result.stderr)
        game_file.write_text(saved)
        for path in (paths[1] / 'meshes/tower.nif', next(paths[2].glob('textures/*.dds'))):
            previous = path.read_bytes(); path.write_bytes(b'corrupt source')
            try:
                build_static_variants(db, archive, sun_dir, sun, ambient, [reference], out)
            except ValueError: pass
            else: raise AssertionError(f'Corrupt selected source silently accepted: {path.name}')
            finally: path.write_bytes(previous)
            assert archive._dependency_scopes == [] and archive._version_choices == {}
        # Rebuild after failed conversion: no leaked views, stale mesh colours or missing alternatives.
        rows = build_static_variants(db, archive, sun_dir, sun, ambient, [reference], out)
        game['distant_static_variants'] = rows; game_file.write_text(json.dumps(game))
        native_data(run(out, 'a,b,c'))
    print('Distant static record/mesh/texture sources: sixteen combinations match independently converted native vertices, colours and indices; DDS-to-TGA fallback, shared/additive absence, three reloads and malformed/corrupt selection PASS')


def selected_profile():
    from convert_cell import EXTERIOR_SUN_DIR
    from mwfiles import load_db
    stage = ROOT / 'build/actor-clean-source-stage'
    source = ROOT / 'build/esp-clean-actor-dependencies-balmora'
    db = load_db(stage / 'Data Files/Morrowind.esm')
    archive = Archives(overlays=json.loads((stage / 'asset-overlays.json').read_text()))
    references = json.loads((stage / 'cell-reference-variants.json').read_text())['reference_variants']
    ini = configparser.ConfigParser(interpolation=None, strict=False)
    ini.read(stage / 'Morrowind.ini', encoding='cp1252')
    wx = {name: np.array([int(part) for part in ini['Weather Clear'][key].split(',')[:3]]) / 255.0
          for name, key in (('sun', 'Sun Day Color'), ('ambient', 'Ambient Day Color'))}
    with tempfile.TemporaryDirectory(prefix='mw3ds-distant-selected-') as temporary:
        out = Path(temporary).resolve()
        for name in ('distant.bin', 'distant_statics.bin'):
            shutil.copyfile(source / name, out / name)
        rows = build_static_variants(db, archive, EXTERIOR_SUN_DIR, wx['sun'], wx['ambient'], references, out)
        assert len(rows) == 3, [(row['id'], len(row['profiles'])) for row in rows]
        providers = {source for row in rows for asset in row['assets'] for version in asset['versions']
                     for source in version['sources'] if source}
        game = {'cell': 'Balmora', 'chargen': False, 'distant_static_variants': rows,
                'cells': [{'name': 'Balmora', 'file': 'ext_m3_m3', 'grid': [-3, -3], 'interior': False}]}
        (out / 'game.json').write_text(json.dumps(game))
        phases = native_data(run(out, ','.join(sorted(providers)), '-3,-3'))
        assert phases[0][:2] == (2300, 9186) and phases[0] != phases[1], phases
        assert archive._dependency_scopes == [] and archive._version_choices == {}
    print('Clean-master 17-ESP distant pack: three real cells retain earlier reference/object choices, legacy sidecar compatibility and exact native reload restoration PASS')


if __name__ == '__main__':
    main()
    if '--selected' in sys.argv: selected_profile()
