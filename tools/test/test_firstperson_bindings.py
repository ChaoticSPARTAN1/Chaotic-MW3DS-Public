"""BODY/race/item record choices composed with binary overrides, using installed meshes."""
import copy
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from firstperson import FirstPerson
from firstperson_bindings import build_firstperson_bindings, binding_pieces
from firstperson_media import build_firstperson_media, build_firstperson_record_variants
from mwfiles import Archives, Record, load_db
from textures import TextureSet
from test_mesh_geometry import layers
from test_firstperson_records import native

ROOT = Path(__file__).resolve().parents[2]


def modify(record, **fields):
    return Record(record.tag, record.flags, [(tag, fields.get(tag, data)) for tag, data in record.subs]
                  + [(tag, data) for tag, data in fields.items() if record.get(tag) is None])


def main():
    original = Archives(); installed = load_db()
    hand = installed['objects']['b_n_breton_m_hand']
    hand1 = installed['objects']['b_n_breton_m_hand.1st']
    chitin = installed['objects']['a_m_chitin_gauntlet.1st']
    wrist = installed['objects']['b_n_breton_m_wrist']
    head = installed['objects']['b_n_breton_m_head_01']
    otherhead = installed['objects']['b_n_breton_f_head_01']
    hair = installed['objects']['b_n_breton_m_hair_01']
    race = installed['RACE']['breton']
    with tempfile.TemporaryDirectory(prefix='mw3ds-fp-bindings-') as temporary:
        root = Path(temporary).resolve()
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        layers(root, paths, [{'meshes/old_hand.nif': original.read('meshes/' + hand1.zstr('MODL'))}, {},
                            {'meshes/old_hand.nif': original.read('meshes/' + chitin.zstr('MODL'))}, {}])
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas], data_files=paths[0], overlays=paths[1:])
        normal = modify(hand, NAME=b'hand\0')
        first = modify(hand1, NAME=b'hand.1st\0', MODL=b'old_hand.nif\0')
        changedfirst = modify(first, MODL=chitin.zstr('MODL').encode() + b'\0')
        female = modify(normal, NAME=b'female\0', BYDT=bytes((5, 0, 1, 0)))
        oldwrist = modify(wrist, NAME=b'wrist\0')
        moved = modify(oldwrist, FNAM=b'Other\0')
        oldhead = modify(head, NAME=b'head\0')
        newhead = modify(oldhead, MODL=otherhead.zstr('MODL').encode() + b'\0')
        addedhair = modify(hair, NAME=b'hair\0')
        other = modify(race, NAME=b'other\0')
        addedrace = modify(race, NAME=b'addedrace\0')
        addedbody = modify(normal, NAME=b'addedskin\0', FNAM=b'addedrace\0')
        def armor(male):
            return Record('ARMO', 0, [('NAME', b'gloves\0'), ('INDX', bytes((6,))),
                                      ('BNAM', male.encode() + b'\0'), ('CNAM', b'female\0')])
        basearmor, changedarmor = armor('hand'), armor('wrist')
        chains = {'hand.1st': [('', first), ('a', changedfirst)], 'female': [('a', female)],
                  'wrist': [('', oldwrist), ('b', moved)], 'head': [('', oldhead), ('a', newhead)],
                  'hair': [('a', addedhair)], 'addedskin': [('b', addedbody)],
                  'gloves': [('', basearmor), ('b', changedarmor)]}
        db = {'objects': {'hand': normal, **{key: chain[-1][1] for key, chain in chains.items()}},
              'object_variants': chains, 'RACE': {'breton': race, 'other': other, 'addedrace': addedrace},
              'race_variants': {'addedrace': [('b', addedrace)]}}
        out = root / 'pack'; (out / 'fp').mkdir(parents=True)
        converter = FirstPerson(db, archive, TextureSet(archive, 128), out / 'fp')
        firstperson = {'races': {name: converter.race_entry(record) for name, record in db['RACE'].items()},
                       'items': {'gloves': converter.item_entry(changedarmor)}, 'third': converter.third_person({'gloves': {}})}
        record_choices = build_firstperson_record_variants(converter, {'gloves': {}})
        bindings = build_firstperson_bindings(converter, {'gloves': {}})
        assert {(row['kind'], row['id']) for row in bindings} == {('race', name) for name in db['RACE']} | {('item', 'gloves')}
        converter.write()
        media = build_firstperson_media(converter)
        assert any(row['id'].startswith('binding_') for row in media)
        for row in bindings:
            for profile in row['profiles']:
                assert all((out / 'fp' / (piece + '.fpm')).exists() for piece in binding_pieces(row, profile))
        game = {'cell': 'Test', 'chargen': False, 'firstperson': firstperson,
                'firstperson_record_variants': record_choices, 'firstperson_bindings': bindings, 'firstperson_media': media}
        game_file = out / 'game.json'; game_file.write_text(json.dumps(game))
        results = {}
        for mask in range(4):
            disabled = {name for bit, name in enumerate(('a', 'b')) if mask & (1 << bit)}
            phases = native(out, ','.join(sorted(disabled)))
            results[mask] = phases[1]
            # Independently convert the selected record/archive view as the oracle.
            view = {**db, 'objects': dict(db['objects']), 'RACE': dict(db['RACE'])}
            for table, histories in (('objects', chains), ('RACE', db['race_variants'])):
                for name, chain in histories.items():
                    selected = next((record for source, record in reversed(chain) if not source or source not in disabled), None)
                    if selected is None: view[table].pop(name, None)
                    else: view[table][name] = selected
            choices = {path: next((version for version in reversed(archive.versions(path)) if version.active(disabled)), None)
                       for path in archive.owned_names('.nif')}
            selected_archive = archive.with_versions(choices)
            expected_out = root / ('expected-' + str(mask)); (expected_out / 'fp').mkdir(parents=True)
            expected = FirstPerson(view, selected_archive, TextureSet(selected_archive, 128), expected_out / 'fp')
            first = {'races': {name: expected.race_entry(record) for name, record in view['RACE'].items()},
                     'items': {'gloves': expected.item_entry(view['objects']['gloves'])}, 'third': expected.third_person({'gloves': {}})}
            expected.write()
            (expected_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False, 'firstperson': first}))
            reference = native(expected_out)[1]
            actual = {key: value[1:] for key, value in phases[1].items() if int(value[1])}
            assert actual == {key: value[1:] for key, value in reference.items() if int(value[1])}, (mask, actual, reference)
            skin = ('breton', 'skin-first', '6', '0'); female_skin = ('breton', 'skin-first', '6', '1')
            if 'a' in disabled: assert phases[1][skin][1:] == phases[1][female_skin][1:]
            else: assert phases[1][skin][1:] != phases[1][female_skin][1:]
            assert any(key[0] == 'breton:hair' for key in actual) == ('a' not in disabled)
            assert any(key[0] == 'addedrace' for key in actual) == ('b' not in disabled)
            assert any(key[0] == 'other' for key in actual) == ('b' not in disabled)
        assert results[2][('breton', 'skin-first', '6', '0')][1:] != results[3][('breton', 'skin-first', '6', '0')][1:]
        # An additive .1st record must reveal the ordinary BODY model when absent.
        additive_db = {**db, 'object_variants': {**chains, 'hand.1st': [('a', changedfirst)]}}
        additive_out = root / 'additive-first'; (additive_out / 'fp').mkdir(parents=True)
        additive = FirstPerson(additive_db, archive, TextureSet(archive, 128), additive_out / 'fp')
        additive_rows = build_firstperson_bindings(additive, {'gloves': {}})
        additive.write()
        (additive_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False,
                                                         'firstperson_bindings': additive_rows,
                                                         'firstperson_media': build_firstperson_media(additive)}))
        phases = native(additive_out, 'a')
        skin = ('breton', 'skin-first', '6', '0')
        assert phases[0][skin][1:] != phases[1][skin][1:]
        plain_out = root / 'ordinary-body'; (plain_out / 'fp').mkdir(parents=True)
        plain = FirstPerson({'objects': {'hand': normal}}, archive, TextureSet(archive, 128), plain_out / 'fp')
        piece = plain.piece(normal.zstr('MODL'), 6); plain.write()
        (plain_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False,
                                                       'firstperson': {'races': {'breton': {'m': {'6': piece}}}}}))
        assert phases[1][skin][1:] == native(plain_out)[1][skin][1:]
        original_game = game_file.read_text()
        for problem in ('duplicate', 'missing', 'escape', 'head-type', 'slots'):
            broken = copy.deepcopy(game)
            if problem == 'duplicate': broken['firstperson_bindings'].append(copy.deepcopy(bindings[0]))
            elif problem == 'missing': broken['firstperson_bindings'][0]['profiles'] = []
            elif problem == 'escape': broken['firstperson_bindings'][0]['profiles'][0]['first']['m']['6'] = '../escape'
            elif problem == 'head-type': broken['firstperson_bindings'][0]['profiles'][0]['heads']['m'] = [['head', 42]]
            else: broken['firstperson_bindings'][0]['profiles'][0]['first']['m']['99'] = 'invalid'
            game_file.write_text(json.dumps(broken)); native(out, ok=False)
        game_file.write_text(original_game)
        selected = results[0][('breton:head', 'head', '0', '0')][0] + '.fpm'
        saved = (out / 'fp' / selected).read_bytes()
        (out / 'fp' / selected).unlink(); native(out, ok=False)
        (out / 'fp' / selected).write_bytes(b'corrupt'); native(out, ok=False)
        (out / 'fp' / selected).write_bytes(saved); native(out)
        assert not archive._version_choices and not archive._dependency_scopes
        print('player BODY/race bindings: real skin/head/hair/worn geometry equals independent conversions for four record/binary source combinations; female fallback, moved race, additive BODY/RACE and .1st absence, three reloads, missing/corrupt/malformed selection and archive isolation PASS')


def selected_profile():
    stage = ROOT / 'build/actor-clean-source-stage'
    db = load_db(stage / 'Data Files/Morrowind.esm')
    archive = Archives(overlays=json.loads((stage / 'asset-overlays.json').read_text()))
    with tempfile.TemporaryDirectory(prefix='mw3ds-fp-real-body-') as temporary:
        out = Path(temporary).resolve(); (out / 'fp').mkdir()
        converter = FirstPerson(db, archive, TextureSet(archive, 128), out / 'fp')
        rows = build_firstperson_bindings(converter, {name: {} for name in db['objects']})
        assert rows and all(row['kind'] == 'item' for row in rows)
        names = {row['id'] for row in rows}
        owners = {source for row in rows for asset in row['assets'] for version in asset['versions']
                  for source in version['sources'] if source}
        firstperson = {'items': {name: converter.item_entry(db['objects'][name]) for name in names},
                       'third': {'items': {name: converter.third_item_entry(db['objects'][name]) for name in names}}}
        records = build_firstperson_record_variants(converter, {name: {} for name in names})
        converter.write()
        (out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False, 'firstperson': firstperson,
                                                 'firstperson_record_variants': records,
                                                 'firstperson_bindings': rows, 'firstperson_media': build_firstperson_media(converter)}))
        phases = native(out, ','.join(sorted(owners)))
        assert any(int(value[1]) for value in phases[0].values())
        assert not phases[1], phases[1]
        assert {'domina_gauntlet_l', 'domina_gauntlet_r'} <= names, names
        print(f'selected 17-ESP profile: {len(rows)} actual clothing/armor BODY dependency profiles across {len(owners)} ESP providers; loaded meshes disappear with their records and exactly restore on re-enable PASS')


if __name__ == '__main__':
    main()
    if '--selected' in sys.argv: selected_profile()
