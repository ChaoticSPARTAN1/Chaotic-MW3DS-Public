"""Joint NPC record dependencies and binary assets against independent full conversions."""
import copy
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
import convert_cell
import npcstats
import textures
from actor_dependencies import build_actor_dependencies, prepare_actor_dependencies, RecordInputs
from actors import write_skeletons
from animlayers import npc_skeletons
from build_game import actor_entry
from mwfiles import Archives, Record, load_db
from test_firstperson_bindings import modify
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / 'build/native/mw3ds-native.exe'


def native(out, disabled='', ok=True):
    env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(out)
    env['MW3DS_DISABLED_ESP_IDS'] = disabled
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
    assert (result.returncode == 0) == ok, result.stdout + result.stderr
    if not ok: return
    phases = []
    for pass_id in range(3):
        rows = {line.split('\t')[0]: line.split('\t')[3:] for line in result.stdout.splitlines()
                if line.startswith(('ACTORMEDIA\t', 'ACTORSTATS\t', 'ACTORGEOMETRY\t')) and line.split('\t')[1] == str(pass_id)}
        assert len(rows) == 3, result.stdout
        phases.append(rows)
    assert phases[0] == phases[2], phases
    return phases


def skeletons(converter, out):
    npc_skeletons(converter)
    for index, skeleton in enumerate(converter.skeletons):
        write_skeletons(out / 'cells' / f'skel_{index}.skl', [skeleton])


def selected_db(db, disabled):
    view = dict(db)
    for table, history in (('objects', 'object_variants'), ('RACE', 'race_variants'),
                           ('CLAS', 'class_variants'), ('SPEL', 'spell_variants')):
        view[table] = dict(db[table])
        for name, chain in db.get(history, {}).items():
            selected = next((record for source, record in reversed(chain) if not source or source not in disabled), None)
            if selected is None: view[table].pop(name, None)
            else: view[table][name] = selected
    view['LEVI'] = dict(db['LEVI'])
    for name, chain in db.get('leveled_item_variants', {}).items():
        selected = next((record for source, record in reversed(chain) if not source or source not in disabled), None)
        if selected is None: view['LEVI'].pop(name, None)
        else:
            entries = []; item = None
            for tag, data in selected.subs:
                if tag == 'INAM': item = data.split(b'\0', 1)[0].decode('latin-1')
                elif tag == 'INTV' and item: entries.append((struct.unpack('<H', data)[0], item)); item = None
            view['LEVI'][name] = entries
    return view


def main():
    installed = load_db(); original = Archives()
    source = installed['objects']['ranis athrys']
    basehead = installed['objects'][source.zstr('BNAM').lower()]
    donors = [basehead, installed['objects']['b_n_breton_f_head_01'], installed['objects']['b_n_breton_m_head_01']]
    with tempfile.TemporaryDirectory(prefix='mw3ds-actor-deps-') as temporary:
        root = Path(temporary).resolve(); paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        layers(root, paths, [{'meshes/old_head.nif': original.read('meshes/' + donors[0].zstr('MODL')),
                             'meshes/new_head.nif': original.read('meshes/' + donors[1].zstr('MODL'))}, {},
                            {'meshes/old_head.nif': original.read('meshes/' + donors[2].zstr('MODL'))}, {}])
        # Binary provider b and the race/ability record provider b can remain
        # enabled while head record provider a is switched independently.
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas], data_files=paths[0], overlays=paths[1:])
        base_npc = modify(source, NAME=b'fixture_npc\0', BNAM=b'fixture_head\0', CNAM=b'fixture_class\0',
                          NPDT=struct.pack('<hbbb3xi', 2, 50, 0, 0, 100))
        base_npc = Record(base_npc.tag, base_npc.flags, [(tag, data) for tag, data in base_npc.subs if tag != 'NPCO']
                          + [('NPCO', struct.pack('<i', 1) + b'fixture_list\0'), ('NPCS', b'fixture_ability\0'),
                             ('NPCS', b'fixture: unused ability\0')])
        latest_npc = modify(base_npc, NPDT=struct.pack('<hbbb3xi', 5, 50, 0, 0, 100))
        oldhead = modify(basehead, NAME=b'fixture_head\0', MODL=b'old_head.nif\0')
        newhead = modify(oldhead, MODL=b'new_head.nif\0')
        race_id = source.zstr('RNAM').lower(); oldrace = installed['RACE'][race_id]
        radt = bytearray(oldrace.get('RADT')); struct.pack_into('<f', radt, 124, 1.3); struct.pack_into('<f', radt, 132, 1.15)
        struct.pack_into('<i', radt, 136, struct.unpack_from('<i', radt, 136)[0] | 2)
        newrace = modify(oldrace, RADT=bytes(radt))
        oldclass = modify(installed['CLAS'][source.zstr('CNAM').lower()], NAME=b'fixture_class\0')
        cldt = bytearray(oldclass.get('CLDT')); struct.pack_into('<3i', cldt, 0, 0, 5, 0)
        newclass = modify(oldclass, CLDT=bytes(cldt))
        def leveled(item): return Record('LEVI', 0, [('NAME', b'fixture_list\0'), ('INAM', item.encode() + b'\0'), ('INTV', struct.pack('<H', 1))])
        oldlist, newlist = leveled('iron cuirass'), leveled('chitin cuirass')
        def ability(kind, magnitude):
            return Record('SPEL', 0, [('NAME', b'fixture_ability\0'), ('SPDT', struct.pack('<3i', kind, 0, 0)),
                                     ('ENAM', struct.pack('<hbbiiiii', 117, -1, -1, 0, 0, 0, magnitude, magnitude))])
        oldspell, newspell = ability(1, 10), ability(2, 25)
        chains = {'fixture_npc': [('', base_npc), ('d', latest_npc)], 'fixture_head': [('', oldhead), ('a', newhead)]}
        db = {**installed, 'objects': {**installed['objects'], 'fixture_npc': latest_npc, 'fixture_head': newhead},
              'object_variants': chains, 'RACE': {**installed['RACE'], race_id: newrace},
              'race_variants': {race_id: [('', oldrace), ('b', newrace)]},
              'CLAS': {**installed['CLAS'], 'fixture_class': newclass},
              'class_variants': {'fixture_class': [('', oldclass), ('c', newclass)]},
              'LEVI': {**installed['LEVI'], 'fixture_list': [(1, 'chitin cuirass')]},
              'leveled_item_variants': {'fixture_list': [('', oldlist), ('c', newlist)]},
              'SPEL': {**installed['SPEL'], 'fixture_ability': newspell},
              'spell_variants': {'fixture_ability': [('', oldspell), ('b', newspell)]}}
        out = root / 'pack'; (out / 'cells').mkdir(parents=True)
        with patch.object(convert_cell, 'OUT', out), patch.object(textures, 'OUT', out):
            converter = convert_cell.Converter(db, archive, textures.TextureSet(archive, 128))
            baseline = [converter.convert_actor_media(record, {}, None, 'baseline_' + str(version))[0]
                        for version, record in enumerate((base_npc, latest_npc))]
            previous_levi = npcstats._LEVI
            rows = [build_actor_dependencies(converter, record, version, 'baseline_' + str(version))
                    for version, record in enumerate((base_npc, latest_npc))]
            # Raw NPC entries retain travel tuples until build_game normalises
            # their baseline. Dependency profiles must read only derived stats;
            # merchants in the complete selected pack exercise this shape.
            for row in rows:
                for profile in row['profiles']:
                    profile['actor']['travel'] = [[[1, 2, 3], [0, 0, 0], None]]
            assert npcstats._LEVI is previous_levi and converter.npcs.arch is archive and converter.media_context is None
            assert all(any(asset['id'].endswith('.record') for asset in row['assets']) for row in rows)
            assert all(any(asset['id'].endswith('old_head.nif') for asset in row['assets']) for row in rows)
            skeletons(converter, out)
            versions = [{'source': owner, 'actor': {**actor_entry(record, db), **baseline[index], 'media_version': index}}
                        for index, (owner, record) in enumerate((('', base_npc), ('d', latest_npc)))]
            game = {'cell': 'Test', 'chargen': False, 'actors': [versions[1]['actor']],
                    'actor_variants': [{'id': 'fixture_npc', 'versions': versions}], 'actor_media': rows}
            game_file = out / 'game.json'; game_file.write_text(json.dumps(game))
            outcomes = []
            for mask in range(16):
                disabled = {name for bit, name in enumerate(('a', 'b', 'c', 'd')) if mask & (1 << bit)}
                phases = native(out, ','.join(sorted(disabled))); actual = phases[1]
                view = selected_db(db, disabled); record = view['objects']['fixture_npc']
                selected_archive = archive.with_disabled(disabled)
                reference_out = root / ('reference-' + str(mask)); (reference_out / 'cells').mkdir(parents=True)
                with patch.object(convert_cell, 'OUT', reference_out), patch.object(textures, 'OUT', reference_out):
                    reference = convert_cell.Converter(view, selected_archive, textures.TextureSet(selected_archive, 128))
                    media = reference.convert_actor_media(record, {}, None)[0]; skeletons(reference, reference_out)
                    (reference_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False,
                        'actors': [{**actor_entry(record, view), **media}],
                        'actor_media': [{'id': 'fixture_npc', 'version': 0, 'assets': [{'id': 'fixed', 'versions': [{'sources': ['']}]}],
                                         'profiles': [{'versions': [0], **media}]}]}))
                expected = native(reference_out)[1]
                assert actual['ACTORMEDIA'][4:] == expected['ACTORMEDIA'][4:], (mask, actual, expected)
                assert actual['ACTORGEOMETRY'] == expected['ACTORGEOMETRY'], (mask, actual, expected)
                assert actual['ACTORSTATS'] == expected['ACTORSTATS'], (mask, actual, expected)
                outcomes.append(actual)
            assert len({tuple(outcome['ACTORGEOMETRY']) for outcome in outcomes}) >= 3
            assert outcomes[0]['ACTORSTATS'] != outcomes[4]['ACTORSTATS']
            assert outcomes[0]['ACTORMEDIA'][6:8] != outcomes[2]['ACTORMEDIA'][6:8]
            assert outcomes[8]['ACTORSTATS'] != outcomes[0]['ACTORSTATS']
            assert outcomes[0]['ACTORSTATS'][-1] == 'fixture_ability,' and outcomes[2]['ACTORSTATS'][-1] == ''
            record_only_out = root / 'record-only'; (record_only_out / 'cells').mkdir(parents=True)
            with patch.object(convert_cell, 'OUT', record_only_out), patch.object(textures, 'OUT', record_only_out):
                plain_archive = Archives(bsa_names=[bsa.path for bsa in original.bsas], data_files=paths[0], overlays=[])
                plain = convert_cell.Converter(db, plain_archive, textures.TextureSet(plain_archive, 128))
                plain.convert_actor_media(latest_npc, {}, None)
                ordinary = dict(plain.skel_index)
                assert build_actor_dependencies(plain, latest_npc, 1)
                assert plain.skel_index == ordinary and len(plain.skeletons) > len(ordinary)
                plain.save_cache()
                reloaded = convert_cell.Converter(db, plain_archive, textures.TextureSet(plain_archive, 128))
                assert reloaded.skel_index == ordinary
            scale_out = root / 'scale-only'; (scale_out / 'cells').mkdir(parents=True)
            scale_radt = bytearray(newrace.get('RADT'))
            struct.pack_into('<i', scale_radt, 136, struct.unpack_from('<i', oldrace.get('RADT'), 136)[0])
            scale_race = modify(newrace, RADT=bytes(scale_radt))
            scale_db = {**db, 'RACE': {**db['RACE'], race_id: scale_race},
                        'race_variants': {race_id: [('', oldrace), ('b', scale_race)]}}
            with patch.object(convert_cell, 'OUT', scale_out), patch.object(textures, 'OUT', scale_out):
                scaled = convert_cell.Converter(scale_db, plain_archive, textures.TextureSet(plain_archive, 128))
                baseline_scale = scaled.convert_actor_media(latest_npc, {}, None)[0]
                row = build_actor_dependencies(scaled, latest_npc, 0)
                skeletons(scaled, scale_out)
                (scale_out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False,
                    'actors': [{**actor_entry(latest_npc, scale_db), **baseline_scale, 'media_scale': baseline_scale['scale']}],
                    'actor_media': [row]}))
                phases = native(scale_out, 'b')
                assert phases[0]['ACTORMEDIA'][0:2] == phases[1]['ACTORMEDIA'][0:2] # shared library and rig
                assert phases[0]['ACTORGEOMETRY'] == phases[1]['ACTORGEOMETRY']
                assert phases[0]['ACTORMEDIA'][6:8] != phases[1]['ACTORMEDIA'][6:8] and phases[1]['ACTORMEDIA'][2] == '1'
            saved_game = game_file.read_text()
            for mutation in ('missing', 'duplicate', 'stats', 'effect', 'scale', 'replace'):
                broken = copy.deepcopy(game)
                if mutation == 'missing': broken['actor_media'][1]['profiles'] = []
                elif mutation == 'duplicate': broken['actor_media'][1]['profiles'].append(broken['actor_media'][1]['profiles'][0])
                elif mutation == 'stats': broken['actor_media'][1]['profiles'][0]['actor']['attributes'] = [1]
                elif mutation == 'effect': broken['actor_media'][1]['profiles'][0]['actor']['const_effects'] = [[3, 'invalid']]
                elif mutation == 'scale': broken['actors'][0]['media_scale'] = [1, 0, 1]
                else: broken['actor_media'][1]['profiles'][0]['replace'] = 'invalid'
                game_file.write_text(json.dumps(broken)); native(out, ok=False)
            game_file.write_text(saved_game); native(out)
            paths[2].joinpath('meshes/old_head.nif').write_bytes(b'corrupt')
            failure_levi = npcstats._LEVI
            try: build_actor_dependencies(converter, latest_npc, 1)
            except (ValueError, struct.error, IndexError): pass
            else: raise AssertionError('corrupt source revealed by earlier BODY record accepted')
            assert converter.npcs.arch is archive and converter.media_context is None and npcstats._LEVI is failure_levi
        print('NPC record dependencies: 16 own-record/BODY/race/class/leveled-equipment/binary choices match independently converted native geometry, scale, rig and stats; exact three reloads, fallback discovery, malformed inputs and failed-conversion restoration PASS')


def selected_profile():
    stage = ROOT / 'build/actor-clean-source-stage'
    db = load_db(stage / 'Data Files/Morrowind.esm')
    archive = Archives(overlays=json.loads((stage / 'asset-overlays.json').read_text()))
    selected = ('ranis athrys', 'sirollus saccus', 'arrille')
    with tempfile.TemporaryDirectory(prefix='mw3ds-actor-real-deps-') as temporary:
        out = Path(temporary).resolve(); (out / 'cells').mkdir()
        with patch.object(convert_cell, 'OUT', out), patch.object(textures, 'OUT', out):
            converter = convert_cell.Converter(db, archive, textures.TextureSet(archive, 128)); inputs = RecordInputs(db, archive)
            rows, actors, variants, work = [], [], [], []
            for name in selected:
                chain = db['object_variants'].get(name, [('', db['objects'][name])])
                entries = []
                for version, (owner, record) in enumerate(chain):
                    key = 'real_' + name.replace(' ', '_') + '_' + str(version)
                    media = converter.convert_actor_media(record, {}, None, key)[0]
                    entries.append({'source': owner, 'actor': {**actor_entry(record, db), **media,
                                                               'media_scale': media['scale'], 'media_version': version}})
                    if prepare_actor_dependencies(converter, record, inputs): work.append((record, version, key))
                actors.append(entries[-1]['actor']); variants.append({'id': name, 'versions': entries})
            for record, version, key in work:
                row = build_actor_dependencies(converter, record, version, key, inputs, prepared=True)
                if row: rows.append(row)
            skeletons(converter, out)
            assert len(rows) == 4 and {row['id'] for row in rows} == set(selected), [(row['id'], row['version']) for row in rows]
            providers = {source for row in rows for asset in row['assets'] for version in asset['versions'] for source in version['sources'] if source}
            assert providers == {'esp_accurate_attack_v1_2_0c17eb47', 'esp_lefemmarmor_133f8d45'}, providers
            (out / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False, 'actors': actors,
                                                      'actor_variants': variants, 'actor_media': rows}))
            env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(out)
            outcomes = []
            for mask in range(4):
                owners = ['esp_accurate_attack_v1_2_0c17eb47', 'esp_lefemmarmor_133f8d45']
                disabled = {owner for bit, owner in enumerate(owners) if mask & (1 << bit)}
                env['MW3DS_DISABLED_ESP_IDS'] = ','.join(sorted(disabled))
                result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
                assert result.returncode == 0, result.stdout + result.stderr
                rows_native = [line.split('\t') for line in result.stdout.splitlines() if line.startswith(('ACTORSTATS\t', 'ACTORGEOMETRY\t'))]
                phases = [{(row[0], row[2].lower()): row[3:] for row in rows_native if row[1] == str(pass_id)} for pass_id in range(3)]
                assert phases[0] == phases[2] and len(phases[1]) == 6
                for name in ('ranis athrys', 'arrille'):
                    index = 10 # accuracy bonus in ACTORSTATS, after attributes/skills/numbers/equipment/resistance
                    expected = 0 if 'esp_accurate_attack_v1_2_0c17eb47' in disabled else actor_entry(db['objects'][name], db).get('accurate_attack_bonus', 0)
                    assert float(phases[1][('ACTORSTATS', name)][index]) == expected
                outcomes.append(phases[1])
            sirollus = ('ACTORGEOMETRY', 'sirollus saccus')
            assert outcomes[0][sirollus] != outcomes[2][sirollus]
            assert converter.npcs.arch is archive and converter.media_context is None
        print('clean-master 17-ESP NPC profile: Ranis, Arrille and both Sirollus records; four source combinations remove/restore Accurate Attack bonuses and actual LeFemm armor geometry through three native reloads PASS')


if __name__ == '__main__':
    main()
    if '--selected' in sys.argv: selected_profile()
