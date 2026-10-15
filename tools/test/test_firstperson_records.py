"""Item record fallback composed with binary source choices and actual LeFemm armor."""
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from firstperson import FirstPerson
from firstperson_media import build_firstperson_media, build_firstperson_record_variants
from mwfiles import Archives, Record, load_db
from textures import TextureSet
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / 'build/native/mw3ds-native.exe'


def native(out, disabled='', ok=True):
    env = os.environ.copy()
    env['MW3DS_FIRSTPERSON_MEDIA_FIXTURE'] = str(out)
    env['MW3DS_DISABLED_ESP_IDS'] = disabled
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
    assert (result.returncode == 0) == ok, result.stdout + result.stderr
    if not ok: return
    lines = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('FPATTACH\t')]
    phases = [{tuple(row[2:6]): row[6:] for row in lines if row[1] == str(pass_id)} for pass_id in range(3)]
    assert phases[0] == phases[2] and phases[0], phases
    return phases


def pack(db, archive, objects, out):
    (out / 'fp').mkdir(parents=True)
    converter = FirstPerson(db, archive, TextureSet(archive, 128), out / 'fp')
    first = {item: converter.item_entry(db['objects'][item]) for item in objects}
    third = {item: converter.third_item_entry(db['objects'][item]) for item in objects}
    variants = build_firstperson_record_variants(converter, objects)
    converter.write()
    media = build_firstperson_media(converter)
    game = {'cell': 'Test', 'chargen': False, 'objects': objects,
            'firstperson': {'items': first, 'third': {'items': third}},
            'firstperson_record_variants': variants, 'firstperson_media': media}
    (out / 'game.json').write_text(json.dumps(game))
    return game


def main():
    original = Archives(); db = load_db()
    donors = [original.read('meshes/' + db['objects'][name].zstr('MODL'))
              for name in ('iron longsword', 'iron dagger', 'iron shortsword')]
    with tempfile.TemporaryDirectory(prefix='mw3ds-fp-records-') as temporary:
        root = Path(temporary).resolve()
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        layers(root, paths, [{'meshes/old_weapon.nif': donors[0], 'meshes/new_weapon.nif': donors[2]},
                            {}, {'meshes/old_weapon.nif': donors[1]}, {}])
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas], data_files=paths[0], overlays=paths[1:])
        def weapon(item, model):
            return Record('WEAP', 0, [('NAME', item.encode() + b'\0'), ('MODL', model.encode() + b'\0')])
        old = weapon('sword', 'old_weapon.nif'); new = weapon('sword', 'new_weapon.nif')
        added = weapon('added', 'new_weapon.nif')
        fixture_db = {'objects': {'sword': new, 'added': added},
                      'object_variants': {'sword': [('', old), ('a', new)], 'added': [('a', added)]}}
        out = root / 'pack'
        game = pack(fixture_db, archive, {'sword': {'type': 'WEAP'}, 'added': {'type': 'WEAP'}}, out)
        assert len(game['firstperson_record_variants']) == 2
        assert any(row['id'].startswith('record_') for row in game['firstperson_media'])
        outcomes = {}
        model_key = ('sword', 'model', '-1', '0')
        first_key = ('sword', 'first', '25', '0')
        for mask in range(4):
            phases = native(out, ','.join(name for bit, name in enumerate(('a', 'b')) if mask & (1 << bit)))
            outcomes[mask] = phases[1]
            assert int(phases[1][model_key][1]) > 0 and int(phases[1][first_key][1]) > 0
            assert any(key[0] == 'added' for key in phases[1]) == (not mask & 1)
        assert outcomes[0][model_key][1:] == outcomes[2][model_key][1:]
        assert outcomes[1][model_key][1:] != outcomes[3][model_key][1:]
        assert len({tuple(outcomes[mask][model_key][1:]) for mask in range(4)}) == 3
        current = (out / 'game.json').read_text()
        for problem in ('duplicate', 'escape', 'slots'):
            invalid = copy.deepcopy(game)
            if problem == 'duplicate': invalid['firstperson_record_variants'].append(invalid['firstperson_record_variants'][0])
            elif problem == 'escape': invalid['firstperson_record_variants'][1]['versions'][0]['first']['model'] = '../escape'
            else: invalid['firstperson_record_variants'][1]['versions'][0]['first']['slots']['99999999999999999'] = ['bad', 'bad']
            (out / 'game.json').write_text(json.dumps(invalid))
            native(out, 'a,b', ok=False)
        (out / 'game.json').write_text(current)
        native(out, 'a,b')
        print('first-person records: 4 record/binary combinations, actual held/dropped geometry, additive absence, isolated earlier namespaces, three reloads and malformed metadata PASS')


def selected_profile():
    stage = ROOT / 'build/actor-clean-source-stage'
    if not (stage / 'Data Files/Morrowind.esm').exists():
        raise FileNotFoundError('Private selected-profile staging data is unavailable')
    db = load_db(stage / 'Data Files/Morrowind.esm')
    overlays = json.loads((stage / 'asset-overlays.json').read_text())
    archive = Archives(overlays=overlays)
    with tempfile.TemporaryDirectory(prefix='mw3ds-fp-lefemm-') as temporary:
        out = Path(temporary).resolve()
        game = pack(db, archive, {'steel_cuirass': {'type': 'ARMO'}}, out)
        assert len(game['firstperson_record_variants']) == 1
        owner = db['object_variants']['steel_cuirass'][-1][0]
        phases = native(out, owner)
        male = ('steel_cuirass', 'third', '3', '0'); female = ('steel_cuirass', 'third', '3', '1')
        assert int(phases[0][female][1]) > 0
        assert phases[0][female][1:] != phases[0][male][1:]
        assert phases[1][female] == phases[1][male]
        assert phases[1][female][1:] == phases[0][male][1:]
        earlier_file = out / 'fp' / (phases[1][female][0] + '.fpm')
        saved = earlier_file.read_bytes()
        earlier_file.unlink()
        native(out, owner, ok=False)
        earlier_file.write_bytes(b'broken')
        native(out, owner, ok=False)
        earlier_file.write_bytes(saved)
        native(out, owner)
        print('selected 17-ESP profile: actual LeFemm Steel Cuirass female torso restores base male fallback geometry, and exactly restores female mesh after re-enable PASS')


if __name__ == '__main__':
    main()
    if '--selected' in sys.argv: selected_profile()
