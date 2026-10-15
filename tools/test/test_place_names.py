"""Compare selected CELL/REGN names and global labels with full independent conversions."""
import base64
import copy
import itertools
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/convert'))
from mwfiles import Record
from level import cell_header_metadata, exterior_name
from place_names import build_place_names
from worldmap import town_labels


def cell(x, name, region='coast'):
    return Record('CELL', 0, [('NAME', name.encode('latin-1') + b'\0'),
                             ('DATA', struct.pack('<Iii', 0, x, 0)),
                             ('RGNN', region.encode() + b'\0')])


def snapshot(source, record):
    return {'source': source, 'flags': record.flags,
            'subs': [(tag, base64.b64encode(data).decode()) for tag, data in record.subs]}


def selected(chains, disabled):
    return {key: next((entry for source, entry in reversed(chain) if not source or source not in disabled), None)
            for key, chain in chains.items()}


def pack(directory, chains, regions, disabled=(), modular=True):
    chosen = {xy: record for xy, record in selected(chains, disabled).items() if record is not None}
    region_names = {key: name for key, name in selected(regions, disabled).items() if name is not None}
    db = {'CELL': chosen, 'REGN': region_names}
    history = {xy: [snapshot(source, record) for source, record in chain]
               for xy, chain in chains.items() if len(chain) > 1 or chain[0][0]} if modular else {}
    names = build_place_names(db, history)
    cells = [{'file': 'ext_' + str(x), 'name': exterior_name(db, (x, 0)), 'interior': False,
              'exterior_name': record.id or '' if record else '', 'grid': [x, 0],
              'region': record.zstr('RGNN') if record else ''}
             for x, y in chains if x != 100 for record in [chosen.get((x, y))]]
    headers = [{'id': 'ext_' + str(x), 'versions': [dict(source=source,
                **cell_header_metadata(record, 'ext_' + str(x))) for source, record in chain]}
               for (x, y), chain in chains.items() if x != 100 and (len(chain) > 1 or chain[0][0])] if modular else []
    labels = town_labels(db, sorted({record.id for record in chosen.values() if record.id}))
    game = {'cell': 'ext_0', 'chargen': False, 'cells': cells,
            'regions': {key: {'name': name, 'ambient': []} for key, name in region_names.items()},
            'map': {'origin': [0, 0], 'labels': [{'text': name, 'x': x, 'y': y} for name, x, y in labels]},
            **{key: value for key, value in names.items() if key != 'map_places'}}
    if modular:
        game['region_variants'] = [{'id': key, 'versions': [{'source': source,
            'entry': {'name': name, 'ambient': []}} for source, name in chain]}
            for key, chain in regions.items() if len(chain) > 1 or chain[0][0]]
    directory.mkdir(exist_ok=True)
    (directory / 'game.json').write_text(json.dumps(game), encoding='utf-8')
    (directory / 'game_cell_header_variants.json').write_text(json.dumps({'cell_header_variants': headers}), encoding='utf-8')
    (directory / 'game_map_places.json').write_text(json.dumps({'map_places': names['map_places']}), encoding='utf-8')
    oracle_cells = {row['file']: [row['name'], row['region']] for row in cells}
    oracle_labels = {name: (x, y, sum(record.id.lower() == name.lower() for record in chosen.values()))
                     for name, x, y in labels}
    return oracle_cells, oracle_labels


def native(directory, disabled=(), code=0):
    env = os.environ.copy()
    sd = ROOT / 'build/native/place-names-fixture-sd' if directory.is_relative_to(ROOT / 'build') else directory / 'sd'
    env.update(MW3DS_PLACE_NAMES_FIXTURE=str(directory), MW3DS_DISABLED_ESP_IDS=','.join(disabled),
               NATIVE_SD=str(sd))
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                            capture_output=True, text=True, encoding='utf-8', timeout=45)
    log = sd / '3ds/mw3ds/log.txt'
    assert result.returncode == code, (result.returncode, result.stdout + result.stderr,
                                      log.read_text(encoding='utf-8', errors='replace') if log.is_file() else '')
    cells, labels, identities = ([{} for _ in range(3)] for _ in range(3))
    for line in result.stdout.splitlines():
        if line.startswith('PLACECELL\t'):
            _, index, file, available, name, region = line.split('\t')
            identities[int(index)][file] = available
            if available == '1': cells[int(index)][file] = [name, region]
        elif line.startswith('PLACELABEL\t'):
            _, index, name, x, y, count = line.split('\t')
            labels[int(index)][name] = (float(x), float(y), int(count))
    return cells, labels, identities


def main():
    chains = {(0, 0): [('', cell(0, 'Old Town')), ('a', cell(0, 'New Town')), ('b', cell(0, ''))],
              (1, 0): [('', cell(1, 'Old Town'))], (-1, 0): [('', cell(-1, 'New Town'))],
              (2, 0): [('a', cell(2, 'Only A'))], (3, 0): [('b', cell(3, '', 'secret'))],
              (4, 0): [('', cell(4, ''))], (5, 0): [('', cell(5, '', 'secret'))],
              (6, 0): [('', cell(6, 'CAFÉ'))],
              (7, 0): [('', cell(7, 'old town'))],
              (8, 0): [('', cell(8, 'Café'))],
              (100, 0): [('', cell(100, 'Unconverted Hamlet')), ('b', cell(100, 'Remote Place'))]}
    regions = {'coast': [('', 'Coastal Wilds'), ('r', 'Renamed Wilds')], 'secret': [('a', 'Secret Coast')]}
    with tempfile.TemporaryDirectory(prefix='mw3ds-place-names-') as temporary:
        root = Path(temporary)
        output = root / 'modular'
        pack(output, chains, regions)
        states = set()
        for mask in itertools.product((False, True), repeat=3):
            disabled = tuple(name for name, off in zip(('a', 'b', 'r'), mask) if off)
            cells, labels, ids = native(output, disabled)
            assert cells[0] == cells[2] and labels[0] == labels[2] and ids[0] == ids[2]
            reference = root / ('reference-' + ''.join(str(int(value)) for value in mask))
            expected_cells, expected_labels = pack(reference, chains, regions, disabled, False)
            actual = native(reference)
            assert cells[1] == actual[0][0] == expected_cells, (disabled, cells[1], expected_cells)
            assert labels[1] == actual[1][0], (disabled, labels[1], actual[1][0])
            assert set(labels[1]) == set(expected_labels), (disabled, labels[1], expected_labels)
            for name, values in expected_labels.items():
                assert max(abs(labels[1][name][i] - values[i]) for i in (0, 1)) < .01
                assert labels[1][name][2] == values[2]
            assert set(ids[1]) == {'ext_' + str(x) for x in (-1, 0, 1, 2, 3, 4, 5, 6, 7, 8)}
            assert all(value == '1' for value in ids[1].values()), ids[1]
            if 'a' in disabled: assert cells[1]['ext_2'] == ['Wilderness', '']
            assert ('Remote Place' in labels[1]) == ('b' not in disabled)
            states.add(json.dumps([cells[1], labels[1]], sort_keys=True))
        assert len(states) == 8
        manifest = output / 'game.json'; original = manifest.read_text(encoding='utf-8')
        part = output / 'game_map_places.json'; original_part = part.read_text(encoding='utf-8')
        for mutation in ('version', 'count', 'missing-version', 'missing-raw', 'raw-type', 'missing-place'):
            value = json.loads(original)
            if mutation == 'version': value['place_names_version'] = 2
            elif mutation == 'count': value['map_places_count'] += 1
            elif mutation == 'missing-version': value.pop('place_names_version')
            elif mutation == 'missing-raw': value['cells'][0].pop('exterior_name')
            elif mutation == 'raw-type': value['cells'][0]['exterior_name'] = 123
            elif mutation == 'missing-place': value['map_places_count'] = 0; part.unlink()
            manifest.write_text(json.dumps(value), encoding='utf-8'); native(output, code=2)
            manifest.write_text(original, encoding='utf-8'); part.write_text(original_part, encoding='utf-8')
        for mutation in ('missing', 'duplicate', 'grid', 'source', 'name', 'empty', 'mismatch'):
            value = json.loads(original_part); rows = value['map_places']
            if mutation == 'missing': rows.pop()
            elif mutation == 'duplicate': rows.append(copy.deepcopy(rows[0]))
            elif mutation == 'grid': rows[0]['grid'][0] = 1.5
            elif mutation == 'source': rows[0]['versions'][0]['source'] = False
            elif mutation == 'name': rows[0]['versions'][0]['name'] = 5
            elif mutation == 'empty': rows[0]['versions'] = []
            elif mutation == 'mismatch': rows[0]['versions'][0]['name'] = 'Wrong place'
            part.write_text(json.dumps(value), encoding='utf-8'); native(output, code=2)
        part.write_text(original_part, encoding='utf-8')
        header = output / 'game_cell_header_variants.json'; original_header = header.read_text(encoding='utf-8')
        value = json.loads(original_header); value['cell_header_variants'][0]['versions'][0].pop('name')
        header.write_text(json.dumps(value), encoding='utf-8'); native(output, code=2)
        header.write_text(original_header, encoding='utf-8')
    print('Place names: eight CELL/REGN masks match independent full conversions; centroids, labels, empty exterior grids, save identities, three reloads and invalid metadata PASS')


def selected_profile():
    from mwfiles import load_db
    stage = ROOT / 'build/actor-clean-source-stage'
    output = ROOT / 'build/esp-clean-actor-dependencies-balmora'
    db = load_db(stage / 'Data Files/Morrowind.esm')
    records = db['CELL']
    places = sorted({record.id for xy, record in records.items() if isinstance(xy, tuple) and record.id})
    expected = {name: (x, y, sum(record.id.lower() == name.lower()
                for xy, record in records.items() if isinstance(xy, tuple)))
                for name, x, y in town_labels(db, places)}
    cells, labels, ids = native(output, ('esp_a1x_balmorastoragehome_c4d4235f',))
    assert labels[0] == labels[1] == labels[2]
    assert set(labels[0]) == set(expected)
    for name, values in expected.items():
        assert max(abs(labels[0][name][i] - values[i]) for i in (0, 1)) < .1
        assert labels[0][name][2] == values[2]
    assert cells[0] == cells[2] and ids[0] == ids[2]
    print('Installed place names:', sum(value[2] for value in expected.values()), 'named exterior cells,',
          len(expected), 'global labels; independent names/centroids/counts and three native reloads PASS')


if __name__ == '__main__':
    selected_profile() if '--selected-profile' in sys.argv else main()
