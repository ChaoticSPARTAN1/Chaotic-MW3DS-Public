"""Drive the real plugin menu, persisted settings, dependencies and restart selection."""
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import zlib

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def game():
    return {'cell': 'Test', 'chargen': False, 'esp_switches_version': 1,
            'mods': [{'id': 'master', 'name': 'Master.esp', 'masters': []},
                     {'id': 'child', 'name': 'Child.esp', 'masters': ['master']},
                     {'id': 'grand', 'name': 'Grandchild.esp', 'masters': ['child']}] +
                    [{'id': 'addon' + str(i), 'name': 'Additional Plugin ' + str(i) + '.esp', 'masters': []}
                     for i in range(6)],
            'globals': {'flag': {'type': 's', 'value': 3}},
            'global_variants': [{'id': 'flag', 'versions': [
                {'source': source, 'entry': {'type': 's', 'value': value}}
                for source, value in (('', 1), ('master', 2), ('child', 3))]}]}


def run(directory, actions, *, data=None, pack='', initial='dormant\n', code=0):
    directory.mkdir()
    (directory / 'game.json').write_text(json.dumps(data or game()), encoding='utf-8')
    app = directory / 'sd/3ds/mw3ds'; app.mkdir(parents=True)
    path = app / ('disabled-esps-' + (pack or 'default') + '.txt')
    if '/' not in pack:
        path.write_text(initial, encoding='ascii')
    (app / 'disabled-esps-untouched.txt').write_text('other_mod\n', encoding='ascii')
    env = os.environ.copy()
    env.update(MW3DS_PLUGIN_MENU_FIXTURE=str(directory), MW3DS_PLUGIN_ACTIONS=';'.join(actions),
               MW3DS_PLUGIN_PACK=pack, NATIVE_SD=str(directory / 'sd'), NATIVE_DRAW='all')
    theme = ROOT / 'build/esp-clean-actor-dependencies-balmora'
    if theme.is_dir(): env['MW3DS_PLUGIN_UI_DATA'] = str(theme)
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], env=env, cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8', timeout=45)
    assert result.returncode == code, (result.returncode, result.stdout, result.stderr,
                                      (app / 'log.txt').read_text(encoding='utf-8', errors='replace'))
    states, globals = [], {}
    for line in result.stdout.splitlines():
        if line.startswith('PLUGINSTATE\t'):
            _, index, action, ok, loaded, pending, saved, error, focus, scroll, screen = line.split('\t')
            states.append({'action': action, 'ok': ok == '1', 'loaded': set(filter(None, loaded.split(','))),
                           'pending': set(filter(None, pending.split(','))), 'saved': set(filter(None, saved.split(','))),
                           'error': error, 'focus': int(focus), 'scroll': int(scroll), 'screen': int(screen)})
        elif line.startswith('PLUGINGLOBAL\t'):
            _, index, name, value = line.split('\t'); globals[int(index), name] = float(value)
        elif line.startswith('PLUGINFILTER\t'):
            _, index, effect, running, legacy_changed = line.split('\t')
            globals[int(index), 'filters'] = (float(effect), int(running), int(legacy_changed))
        elif line.startswith('PLUGINPAUSE\t'):
            _, index, paused = line.split('\t'); globals[int(index), 'paused'] = int(paused)
    assert (app / 'disabled-esps-untouched.txt').read_text() == 'other_mod\n'
    for image in directory.glob('*.bmp'):
        Image.open(image).crop((40, 240, 360, 480)).save(image.with_suffix('.png'))
    return states, globals, path


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-plugin-menu-') as temporary:
        root = Path(temporary)
        actions = ['open', 'toggle:master:0', 'toggle:grand:0', 'toggle:child:0', 'toggle:master:0',
                   'toggle:grand:1', 'toggle:child:1', 'save', 'restart', 'toggle:master:1', 'save',
                   'restart', 'toggle:child:1', 'toggle:grand:1', 'save', 'restart', 'toggle:unknown:0']
        states, values, path = run(root / 'dependencies', actions)
        assert not states[1]['ok'] and states[1]['error'] == 'Child.esp requires Master.esp.'
        assert states[1]['pending'] == {'dormant'}
        assert not states[5]['ok'] and states[5]['error'] == 'Grandchild.esp requires Child.esp.'
        assert not states[6]['ok'] and states[6]['error'] == 'Child.esp requires Master.esp.'
        assert states[7]['ok'] and states[7]['loaded'] == {'dormant'}
        assert states[7]['saved'] == {'master', 'child', 'grand', 'dormant'}
        assert values[7, 'flag'] == 3 and values[8, 'flag'] == 1
        assert all(values[i, 'paused'] == 1 for i in range(len(states)))
        assert values[10, 'flag'] == 1 and values[11, 'flag'] == 2 and values[15, 'flag'] == 3
        assert path.read_text() == 'dormant\n' and not states[-1]['ok']
        states, _, path = run(root / 'cancel', ['open', 'toggle:grand:0', 'back', 'open'])
        assert states[-1]['pending'] == {'dormant'} and path.read_text() == 'dormant\n'
        for failure, prefix in (('blocktmp', 'Could not write'), ('failrename', 'Could not replace')):
            actions = ['open', 'toggle:grand:0', failure, 'save']
            if failure == 'blocktmp': actions.append('unblocktmp')
            actions += ['open', 'toggle:grand:0', 'save', 'restart']
            states, values, path = run(root / failure, actions)
            assert not states[3]['ok'] and states[3]['error'].startswith(prefix), states
            assert states[3]['saved'] == states[3]['loaded'] == {'dormant'}
            assert states[4 if failure == 'failrename' else 5]['pending'] == {'dormant'}
            assert states[-1]['loaded'] == {'grand', 'dormant'} and values[len(actions)-1, 'flag'] == 3
            assert path.read_text() == 'dormant\ngrand\n'
            assert not path.with_suffix('.txt.bak').exists() and not path.with_suffix('.txt.tmp').exists()
        states, _, path = run(root / 'recovery', ['open', 'backup', 'restart', 'toggle:grand:1', 'save', 'restart'],
                              initial='grand\ndormant\n')
        assert states[2]['loaded'] == {'grand', 'dormant'} and states[-1]['loaded'] == {'dormant'}
        assert path.read_text() == 'dormant\n' and not path.with_suffix('.txt.bak').exists()
        states, _, path = run(root / 'other-pack', ['open', 'toggle:grand:0', 'save', 'restart'], pack='other')
        assert path.name == 'disabled-esps-other.txt' and states[-1]['loaded'] == {'grand', 'dormant'}
        states, _, _ = run(root / 'invalid-pack', ['open', 'toggle:grand:0', 'save'], pack='../escape')
        assert not states[-1]['ok'] and 'cannot save' in states[-1]['error']
        for mutation in ('version', 'duplicate', 'id', 'name', 'unknown-master', 'late-master', 'self', 'master-type'):
            value = game()
            if mutation == 'version': value['esp_switches_version'] = 2
            elif mutation == 'duplicate': value['mods'].append(copy.deepcopy(value['mods'][0]))
            elif mutation == 'id': value['mods'][0]['id'] = '../escape'
            elif mutation == 'name': value['mods'][0].pop('name')
            elif mutation == 'unknown-master': value['mods'][1]['masters'] = ['unknown']
            elif mutation == 'late-master': value['mods'][0]['masters'] = ['grand']
            elif mutation == 'self': value['mods'][0]['masters'] = ['master']
            elif mutation == 'master-type': value['mods'][1]['masters'] = [123]
            run(root / mutation, ['open'], data=value, code=2)
        value = game(); value.pop('esp_switches_version')
        states, _, path = run(root / 'legacy', ['open', 'toggle:grand:0', 'save', 'shot:legacy'], data=value)
        assert not states[1]['ok'] and not states[2]['ok'] and path.read_text() == 'dormant\n'
        legacy_without_names = copy.deepcopy(value)
        for row in legacy_without_names['mods']: row.pop('name')
        states, _, _ = run(root / 'legacy-ids', ['open'], data=legacy_without_names)
        assert states[0]['ok']
        _, filters, _ = run(root / 'modern-filters', ['legacyoff', 'filters'])
        assert filters[1, 'filters'] == (40, 1, 0), filters
        _, filters, _ = run(root / 'legacy-filters', ['legacyoff', 'filters'], data=value)
        assert filters[1, 'filters'] == (0, 0, 0), filters
        states, _, _ = run(root / 'modern-shortcut', ['mods', 'activate'])
        assert states[0]['screen'] != states[1]['screen']
        states, _, _ = run(root / 'touch-shortcut', ['mods', 'tap:185:32'])
        assert states[0]['screen'] != states[1]['screen']
        shots = ROOT / 'build/plugin-menu-shots'
        # Preserve old visual evidence; use a fresh directory for this run.
        shots = shots / str(time.time_ns()); shots.parent.mkdir(exist_ok=True)
        actions = ['mods', 'plugins', 'tap:160:66', 'shot:dependency', 'tap:160:112', 'tap:160:89',
                   'tap:160:66', 'shot:pending', 'tap:90:220', 'shot:saved', 'restart', 'shot:loaded']
        states, values, _ = run(shots, actions)
        assert states[2]['pending'] == {'dormant'} and states[2]['error']
        assert states[6]['pending'] == {'dormant', 'master', 'child', 'grand'}
        assert states[8]['saved'] == states[6]['pending'] and states[8]['loaded'] == {'dormant'}
        assert values[10, 'flag'] == 1
        states, _, _ = run(root / 'controller', ['open'] + ['down'] * 8 + ['activate', 'down', 'activate', 'restart'])
        assert states[8]['focus'] == 8 and states[8]['scroll'] == 4
        assert states[-1]['loaded'] == {'dormant', 'addon5'}
        print('Plugin menu: dependencies, loaded/next separation, actual touch/controller input, per-pack persistence, restart record selection, cancel, failed writes/renames, backup recovery and invalid catalogs PASS')
        print('Visual evidence:', shots)


def selected_profile():
    data = Path(os.getenv('MW3DS_PLUGIN_MENU_DATA', str(ROOT / 'build/esp-clean-actor-dependencies-balmora')))
    raw = (data / 'game.json').read_bytes()
    metadata = json.loads(zlib.decompress(raw[8:]) if raw[:4] == b'MWZ1' else raw)
    assert metadata['esp_switches_version'] == 1
    index = next(i for i, row in enumerate(metadata['mods']) if 'balmorastoragehome' in row['name'].lower())
    plugin = metadata['mods'][index]['id']
    shots = ROOT / 'build/plugin-menu-shots' / ('selected-' + str(time.time_ns())); shots.mkdir(parents=True)
    actions = ['mods', 'plugins'] + ['down'] * index + ['activate', 'shot:pending', 'save', 'restart', 'shot:disabled']
    actions += ['down'] * index + ['activate', 'save', 'restart', 'shot:restored']
    env = os.environ.copy()
    env.update(MW3DS_PLUGIN_MENU_FIXTURE=str(data), MW3DS_PLUGIN_ACTIONS=';'.join(actions),
               MW3DS_PLUGIN_PACK='', NATIVE_SD=str(shots / 'sd'), NATIVE_DRAW='all', MW3DS_PLUGIN_SHOTS=str(shots))
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], env=env, cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8', timeout=60)
    assert result.returncode == 0, result.stdout[-4000:] + result.stderr
    states = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('PLUGINSTATE\t')]
    saved = [state for state in states if state[2] == 'save']
    restarted = [state for state in states if state[2] == 'restart']
    assert saved[0][3] == '1' and saved[0][4] == '' and saved[0][6] == plugin, saved
    assert restarted[0][4] == plugin and restarted[1][4] == '', restarted
    for path in shots.glob('*.bmp'):
        Image.open(path).crop((40, 240, 360, 480)).save(path.with_suffix('.png'))
    print('Installed plugin menu:', len(metadata['mods']), 'plugins; actual controller selection, save, disabled/restored native catalogs PASS')
    print('Visual evidence:', shots)


if __name__ == '__main__':
    selected_profile() if '--selected-profile' in sys.argv else main()
