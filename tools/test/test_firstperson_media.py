"""Real held-item/rig conversion and native source selection through three reloads."""
import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import struct
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from firstperson import FirstPerson
from firstperson_media import build_firstperson_media
from mwfiles import Archives, load_db
from nif import Nif
from textures import TextureSet
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / 'build/native/mw3ds-native.exe'


def run_native(out, disabled='', ok=True):
    env = os.environ.copy()
    env['MW3DS_FIRSTPERSON_MEDIA_FIXTURE'] = str(out)
    env['MW3DS_DISABLED_ESP_IDS'] = disabled
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=45)
    assert (result.returncode == 0) == ok, result.stdout + result.stderr
    if not ok: return
    rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('FPMEDIA\t')]
    phases = [{row[2]: row[3:] for row in rows if row[1] == str(pass_id)} for pass_id in range(3)]
    assert phases[0] and phases[0] == phases[2], phases
    rigs = [line.split('\t')[2:] for line in result.stdout.splitlines() if line.startswith('FPRIG\t')]
    assert len(rigs) == 3 and rigs[0] == rigs[2], rigs
    skeleton_rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('FPSKELETON\t')]
    skeletons = [{row[2]: row[3:] for row in skeleton_rows if row[1] == str(pass_id)} for pass_id in range(3)]
    assert skeletons[0] == skeletons[2], skeletons
    return phases, rigs, skeletons


def main():
    original = Archives()
    db = load_db()
    models = [original.read('meshes/' + db['objects'][name].zstr('MODL'))
              for name in ('iron longsword', 'iron dagger', 'iron shortsword')]
    arms = [original.read('meshes/' + db['objects'][name].zstr('MODL'))
            for name in ('b_n_breton_m_hand.1st', 'a_m_chitin_gauntlet.1st')]
    key_path = 'meshes/wolf/xskin.1st.kf'
    key_data = original.read(key_path)
    nif = Nif(key_data)
    time, vector = next((time, vector) for block in nif.blocks if block['type'] == 'NiKeyframeData'
                       for time, vector in block['translations']
                       if key_data.count(struct.pack('<4f', time, *vector)) == 1)
    modified_keys = key_data.replace(struct.pack('<4f', time, *vector),
                                    struct.pack('<4f', time, vector[0], vector[1], vector[2] + .125), 1)
    Nif(modified_keys) # preserve the exact format and all original animation groups
    with tempfile.TemporaryDirectory(prefix='mw3ds-fp-media-') as temp:
        root = Path(temp).resolve()
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        alias = 'meshes/test_fp.nif'
        layers(root, paths, [{alias: models[0], 'meshes/test_arm.nif': arms[0]},
            {alias: models[1], 'meshes/added_fp.nif': models[1], 'meshes/test_arm.nif': arms[1], key_path: modified_keys},
            {alias: models[2], 'meshes/base_anim.1st.nif': original.read('meshes/base_animkna.1st.nif')},
            {'meshes/shared_fp.nif': models[0]}])
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas], data_files=paths[0], overlays=paths[1:])
        out = root / 'pack'; (out / 'fp').mkdir(parents=True)
        baseline = FirstPerson({'objects': {}}, archive, TextureSet(archive, 128), out / 'fp')
        held = baseline.piece('test_fp.nif', 25)
        model = baseline.item_model('test_fp.nif')
        added = baseline.item_model('added_fp.nif')
        shared = baseline.item_model('shared_fp.nif')
        arm = baseline.piece('test_arm.nif', 7)
        effect = baseline.vfx_model('test_fp.nif')
        assert arm and effect
        assert baseline.werewolf_parts()
        assert all((held, model, added, shared))
        baseline.write()
        rows = build_firstperson_media(baseline)
        assert len(rows) == 9, [(row['id'], len(row['profiles'])) for row in rows]
        assert any(asset['id'].endswith('.kf') for row in rows for asset in row['assets'])
        game = {'cell': 'Test', 'chargen': False, 'firstperson_media': rows}
        game_file = out / 'game.json'
        game_file.write_text(json.dumps(game))
        outcomes = {}
        wolf_sums = {}
        for mask in range(4):
            disabled = ','.join(name for bit, name in enumerate(('a', 'b')) if mask & (1 << bit))
            phases, rigs, skeletons = run_native(out, disabled)
            wolf_sums[mask] = float(skeletons[1]['wolf.skl'][-1])
            outcomes[mask] = phases[1]
            assert int(phases[1][held + '.fpm'][1]) > 0
            assert int(phases[1][arm + '.fpm'][1]) > 0
            assert int(phases[1][added + '.fpm'][1]) > 0 if not mask & 1 else phases[1][added + '.fpm'] == ['', '0', '0']
            assert int(phases[1][shared + '.fpm'][1]) > 0 if mask != 3 else phases[1][shared + '.fpm'] == ['', '0', '0']
            assert rigs[0] == rigs[1] if not mask & 2 else rigs[0] != rigs[1], rigs
        assert outcomes[0][model + '.fpm'][1:] == outcomes[1][model + '.fpm'][1:]
        assert len({tuple(outcomes[mask][model + '.fpm'][1:]) for mask in range(4)}) == 3, outcomes
        assert outcomes[0][arm + '.fpm'][1:] == outcomes[2][arm + '.fpm'][1:]
        assert outcomes[1][arm + '.fpm'][1:] == outcomes[3][arm + '.fpm'][1:]
        assert outcomes[0][arm + '.fpm'][1:] != outcomes[1][arm + '.fpm'][1:]
        assert all(outcomes[mask][effect + '.fpm'][1:] == outcomes[mask][model + '.fpm'][1:] for mask in range(4))
        assert wolf_sums[0] == wolf_sums[2] and wolf_sums[1] == wolf_sums[3]
        assert abs(wolf_sums[0] - wolf_sums[1] - .125) < .00001, wolf_sums
        original_game = game_file.read_text()
        selected = rows[0]['profiles'][0]['file']
        saved = (out / 'fp' / selected).read_bytes()
        (out / 'fp' / selected).unlink()
        run_native(out, ok=False)
        (out / 'fp' / selected).write_bytes(b'broken')
        run_native(out, ok=False)
        (out / 'fp' / selected).write_bytes(saved)
        for mutation in ('duplicate', 'missing', 'escape'):
            changed = copy.deepcopy(game)
            if mutation == 'duplicate': changed['firstperson_media'].append(copy.deepcopy(rows[0]))
            elif mutation == 'missing': changed['firstperson_media'][0]['profiles'] = []
            else:
                for profile in changed['firstperson_media'][0]['profiles']: profile['file'] = '../escape.fpm'
            game_file.write_text(json.dumps(changed))
            run_native(out, ok=False)
        game_file.write_text(original_game)
        run_native(out)
        assert not archive._version_choices and not archive._dependency_scopes
        corrupt = paths[2] / 'meshes/test_fp.nif'
        corrupt.write_bytes(b'corrupt source NIF')
        try: build_firstperson_media(baseline)
        except Exception: pass
        else: raise AssertionError('source-owned corrupt first-person NIF accepted')
        print('first-person media: real arm/held/dropped/effect meshes, human rigs and werewolf KF animation tracks, 4 source combinations, additive/shared absence, three native reloads, missing/corrupt/duplicate/path profiles and archive isolation PASS')


if __name__ == '__main__': main()
