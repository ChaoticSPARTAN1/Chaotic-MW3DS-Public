"""Terrain profile range changes cannot alter save identities or record metadata."""
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from level import validate_land_references
from mwfiles import Record


def main():
    baseline = {'refs': [{'id': 'wall', 'type': 'STAT', 'pos': [1, 2, 3],
                         'rot': [0, 0, 1], 'scale': 1, 'owner': 'owner',
                         'variant': 'source_ref', 'version': 0,
                         'bbox': [[0, 0, 0], [1, 1, 1]],
                         'ranges': [[103, 0, 3]], 'col': [50, 10]}],
                'npcs': [Record('NPC_', 0, [('NAME', b'actor\0')])]}
    moved = copy.deepcopy(baseline)
    moved['refs'][0].update(ranges=[[87, 0, 3]], col=[34, 10])
    validate_land_references(baseline, moved, 'test')
    for key, value in [('id', 'different'), ('type', 'DOOR'), ('pos', [2, 3, 4]),
                       ('rot', [0, 0, 2]), ('scale', 2), ('owner', 'other'),
                       ('variant', 'other_ref'), ('version', 1), ('mod', 'new_source'),
                       ('bbox', [[1, 1, 1], [2, 2, 2]])]:
        changed = copy.deepcopy(moved)
        changed['refs'][0][key] = value
        try:
            validate_land_references(baseline, changed, 'test')
        except ValueError as error:
            assert 'identity or metadata' in str(error), error
        else:
            raise AssertionError(f'Changed {key} accepted')
    for refs, actors in [([], baseline['npcs']), (baseline['refs'], []),
                         (baseline['refs'], [Record('NPC_', 0, [('NAME', b'other\0')])])]:
        try:
            validate_land_references(baseline, {'refs': refs, 'npcs': actors}, 'test')
        except ValueError:
            pass
        else:
            raise AssertionError('Changed reference count or actor order accepted')
    print('LAND range/collision offsets accepted; reference count, identity, metadata and actor changes rejected PASS')


def real_check():
    """Rebuild the three installed Firemoth cells and load both profiles in native."""
    from convert_cell import Converter
    from level import cell_header_metadata, cell_header_record, exterior_file, read_ini, weather
    from mwfiles import Archives, DATA_FILES, load_db
    from terrain import CELL_SIZE, Terrain
    from textures import OUT, TextureSet

    assert OUT.name == 'firemoth-land-reference-fixture', OUT
    root = Path(__file__).resolve().parents[2]
    db, archive = load_db(), Archives()
    histories = json.loads((DATA_FILES.parent / 'cell-reference-variants.json').read_text())['reference_variants']
    header_history = json.loads((DATA_FILES.parent / 'cell-header-variants.json').read_text())['header_variants']
    lighting = weather(read_ini(), 'Clear')
    grids = [xy for xy in db['CELL'] if isinstance(xy, tuple)]
    walk = (min(x for x, y in grids) * CELL_SIZE, min(y for x, y in grids) * CELL_SIZE,
            (max(x for x, y in grids) + 1) * CELL_SIZE, (max(y for x, y in grids) + 1) * CELL_SIZE)
    texture_set = TextureSet(archive, 256)
    cells, land_rows, profiles, refs = [], {}, [], {}
    provider = 'esp_siege_at_firemoth_b70b9ebe'
    for gx, gy in [(-8, -11), (-7, -11), (-8, -9)]:
        file = exterior_file((gx, gy))
        affected = sorted((xy, chain) for xy, chain in db['land_variants'].items()
                          if abs(xy[0] - gx) <= 1 and abs(xy[1] - gy) <= 1)
        assert affected and {source for _, chain in affected for source, _ in chain if source} == {provider}
        versions = [tuple(len(chain) - 1 for _, chain in affected),
                    tuple(next((i for i in range(len(chain) - 1, -1, -1)
                                if chain[i][0] != provider), -1) for _, chain in affected)]
        made = []
        for off in (0, 1):
            # Build the selected database independently rather than borrowing the
            # baseline reference offsets or the converter's with_records helper.
            selected_db = dict(db, LAND=dict(db['LAND']))
            if off:
                for xy, chain in db['land_variants'].items():
                    earlier = next((record for source, record in reversed(chain) if source != provider), None)
                    if earlier is None: selected_db['LAND'].pop(xy, None)
                    else: selected_db['LAND'][xy] = earlier
            terrain = Terrain(selected_db, gx - 1, gy - 1, gx + 1, gy + 1)
            converter = Converter(db, archive, texture_set, histories)
            filename = file + '_land_off' if off else file
            result = converter.exterior_cell(gx, gy, terrain, walk, lighting, True, 'Firemoth fixture', filename)
            made.append(result)
            refs[filename] = result['refs']
            (OUT / 'cells' / (filename + '.json')).write_text(json.dumps({'refs': result['refs']}))
        validate_land_references(*made, file)
        assert made[0]['refs'] != made[1]['refs'], file
        cells.append({'name': 'Firemoth fixture', 'file': file, 'interior': False, 'grid': [gx, gy]})
        profiles.append({'id': f'{gx},{gy}', 'neighbors': [f'{x},{y}' for (x, y), _ in affected],
                         'textures': [], 'profiles': [{'versions': v, 'file': made[off]['file']}
                                                     for off, v in enumerate(versions)]})
        for xy, chain in affected: land_rows[xy] = {'id': f'{xy[0]},{xy[1]}', 'sources': [source for source, _ in chain]}
    headers = [{'id': exterior_file(tuple(row['cell'])), 'versions': [
        dict(source=version['source'], **cell_header_metadata(cell_header_record(version), exterior_file(tuple(row['cell']))))
        for version in row['versions']]} for row in header_history if row['cell'] in [[-8, -11], [-7, -11], [-8, -9]]]
    (OUT / 'game.json').write_text(json.dumps({'cell': 'Firemoth fixture', 'chargen': False,
        'geometry_reference_version': 1, 'cells': cells, 'cell_header_variants': headers,
        'land_variants': list(land_rows.values()), 'land_geometry': profiles}))
    for cell in cells:
        env = os.environ.copy()
        env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(OUT), MW3DS_DISABLED_ESP_IDS=provider,
                   MW3DS_OBJECT_GEOMETRY_CELL=cell['file'], MW3DS_OBJECT_GEOMETRY_LOAD='1',
                   MW3DS_OBJECT_GEOMETRY_RANGES='1')
        result = subprocess.run([root / 'build/native/mw3ds-native.exe'], cwd=root, env=env,
                                capture_output=True, text=True, timeout=60)
        assert result.returncode == 0, (cell['file'], result.returncode, result.stdout, result.stderr)
        loaded = [[] for _ in range(3)]
        counts = []
        for line in result.stdout.splitlines():
            if line.startswith('OBJECTREF\t'):
                _, p, i, first, count, *ranges = line.split('\t')
                loaded[int(p)].append([int(first), int(count), [list(map(int, r.split(','))) for r in ranges]])
            elif line.startswith('OBJECTGEOMETRY\t'): counts.append(line.split('\t')[2:])
        for p in range(3):
            expected = refs[cell['file'] + ('_land_off' if p == 1 else '')]
            assert loaded[p] == [ref.get('col', [0, 0]) + [ref.get('ranges', [])] for ref in expected], cell['file']
        assert len(counts) == 3 and counts[0] == counts[2] and counts[0] != counts[1], counts
        print(cell['file'], 'native enabled/disabled/restored', counts,
              'all reference ranges/collision bounds match independent terrain conversions PASS')


def pack_check(directory):
    """Check the final world pack, including its combined object/terrain choices."""
    root = Path(__file__).resolve().parents[2]
    def unpack(path):
        raw = path.read_bytes()
        return json.loads(zlib.decompress(raw[8:]) if raw[:4] == b'MWZ1' else raw)
    game = unpack(directory / 'game.json')
    assert game['geometry_reference_version'] == 1 and game['chargen']
    assert len(game['cells']) == 4090, len(game['cells'])
    for file in ('ext_m8_m11', 'ext_m7_m11', 'ext_m8_m9'):
        env = os.environ.copy()
        env.update(MW3DS_OBJECT_GEOMETRY_FIXTURE=str(directory),
                   MW3DS_DISABLED_ESP_IDS='esp_siege_at_firemoth_b70b9ebe',
                   MW3DS_OBJECT_GEOMETRY_CELL=file, MW3DS_OBJECT_GEOMETRY_LOAD='1',
                   MW3DS_OBJECT_GEOMETRY_RANGES='1')
        result = subprocess.run([root / 'build/native/mw3ds-native.exe'], cwd=root, env=env,
                                capture_output=True, text=True, timeout=120)
        assert result.returncode == 0, (file, result.returncode, result.stdout[-4000:], result.stderr)
        loaded, selected, counts = [[] for _ in range(3)], [], []
        for line in result.stdout.splitlines():
            values = line.split('\t')
            if values[0] == 'OBJECTCELL': selected.append(values[3])
            elif values[0] == 'OBJECTREF':
                loaded[int(values[1])].append([int(values[3]), int(values[4]),
                    [list(map(int, r.split(','))) for r in values[5:]]])
            elif values[0] == 'OBJECTGEOMETRY': counts.append(values[2:])
        assert len(selected) == 3 and selected[0] == selected[2] and selected[0] != selected[1], selected
        for p, name in enumerate(selected):
            path = directory / 'cells' / f'{zlib.crc32(name.encode()) & 63:02x}' / (name + '.json')
            expected = unpack(path)['refs']
            assert loaded[p] == [ref.get('col', [0, 0]) + [ref.get('ranges', [])] for ref in expected], (file, p)
        assert len(counts) == 3 and counts[0] == counts[2] and counts[0] != counts[1], counts
        print(file, 'final full-world profiles', selected, counts,
              'all native ranges/collision bounds and exact restoration PASS')


if __name__ == '__main__':
    main()
    if '--real' in sys.argv: real_check()
    if '--pack' in sys.argv: pack_check(Path(sys.argv[sys.argv.index('--pack') + 1]).resolve())
