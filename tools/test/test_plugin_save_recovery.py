"""Actual Session/world save loads across a disabled add-on cell and restored stored items."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
DATA = Path(os.getenv('MW3DS_PLUGIN_SAVE_DATA', str(ROOT / 'build/esp-clean-actor-dependencies-balmora')))
EXE = ROOT / 'build/native/mw3ds-native.exe'


def read_save(path):
    raw = path.read_bytes()
    return json.loads(zlib.decompress(raw[8:]) if raw[:4] == b'MWZ1' else raw)


def main():
    raw = (DATA / 'game.json').read_bytes()
    game = json.loads(zlib.decompress(raw[8:]) if raw[:4] == b'MWZ1' else raw)
    assert game['esp_switches_version'] == 1
    plugin = next(row['id'] for row in game['mods'] if 'balmorastoragehome' in row['name'].lower())
    with tempfile.TemporaryDirectory(prefix='mw3ds-plugin-save-') as temporary:
        root = Path(temporary); app = root / 'sd/3ds/mw3ds'; app.mkdir(parents=True)
        env = os.environ.copy()
        for key in list(env):
            if key.endswith('_FIXTURE'): env.pop(key)
        env.update(NATIVE_SD=str(root / 'sd'), MW3DS_DATA=str(DATA), NATIVE_DRAW='0')
        # Existing preferences from an older build must not suppress selected plugin records.
        (app / 'settings.txt').write_text('mod.accurate_attack=0\nmod.balmora_storage_home=0\nmod.restore_magicka_rat=0\nmod.pfmr_magicka_regen=0\n', encoding='ascii')

        def play(name, start, steps):
            ready = []
            for step in steps:
                if ' CAST:' in step: ready.append('.1 0 0 0 0 FILL')
                ready.append(step)
                if ' CAST:' in step: ready.append('3 0 0 0')
            (app / 'start.txt').write_text(start, encoding='utf-8')
            (app / 'autoinput.txt').write_text('\n'.join(ready) + '\n', encoding='utf-8')
            result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=90)
            log = (app / 'log.txt').read_text(encoding='utf-8', errors='replace')
            (ROOT / 'build' / ('plugin-save-' + name + '.log')).write_text(log, encoding='utf-8')
            assert result.returncode == 0 and 'autoinput: end' in log, (name, result.returncode, log[-4000:])
            assert not re.search(r'expect: FAIL|save: .*FAILED|could not continue|starting a new game', log), (name, log[-4000:])
            unexpected = [line for line in log.splitlines() if 'monitor:' in line and
                          (os.getenv('MW3DS_PLUGIN_SAVE_STRICT') == '1' or
                           not ('Tharys Ancestral Tomb' in line and 'unconverted 1' in line))]
            assert not unexpected, (name, unexpected)
            return log

        def choose(enabled):
            commands = 'open;toggle:' + plugin + ':' + str(int(enabled)) + ';save'
            ui = env.copy(); ui.update(MW3DS_PLUGIN_MENU_FIXTURE=str(DATA), MW3DS_PLUGIN_ACTIONS=commands)
            result = subprocess.run([EXE], cwd=ROOT, env=ui, capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, result.stdout + result.stderr
            states = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('PLUGINSTATE\t')]
            assert len(states) == 3 and all(row[3] == '1' for row in states), states

        play('before', 'Balmora, Guild of Mages', [
            '3 0 0 0 0 MSG', '.3 0 0 0 0 GOD:2', '.1 0 0 0 0 SCREEN:plugins',
            '.1 0 0 0 0 EXPECT:screen:plugins', '.1 0 0 0 0 SCREEN:none',
            '.3 0 0 0 0 PCNAME:Plugin_Persistence',
            '.3 0 0 0 0 SETSKILL:mysticism:100',
            '.3 0 0 0 0 GIVE:gold_001:1234', '.3 0 0 0 0 JOURNALADD:tt_balur:10',
            '.3 0 0 0 0 GOTO:Balmora,_Storage_Home',
            '.3 0 0 0 0 TPIN:373:160:-110:3.14', '.3 0 0 0 0 CAST:mark',
            '.3 0 0 0 0 EXPECT:marked:eq:1', '.3 0 0 0 0 GIVE:daedric%dagger',
            '90 0 0 0 0 PUT:a1x_dwrv_chest00:daedric%dagger',
            '.3 0 0 0 0 EXPECT:refitem:a1x_dwrv_chest00,daedric%dagger:eq:1',
            '.3 0 0 0 0 SAVE:plugin-before'])
        before = read_save(app / 'test_plugin-before.sav')
        choose(False)
        log = play('disabled', 'Balmora, Guild of Mages', [
            '3 0 0 0 0 MSG', '.3 0 0 0 0 GOD:2', '.3 0 0 0 0 LOAD:plugin-before',
            '.3 0 0 0 0 EXPECT:cell:Balmora', '.3 0 0 0 0 EXPECT:journal:tt_balur:ge:10',
            '.3 0 0 0 0 EXPECT:marked:eq:0', '.3 0 0 0 0 CAST:recall',
            '.3 0 0 0 0 EXPECT:cell:Balmora', '.3 0 0 0 0 SAVE:plugin-disabled',
            '.3 0 0 0 0 CAST:mark', '.3 0 0 0 0 EXPECT:marked:eq:1',
            '.3 0 0 0 0 SAVE:plugin-new-mark'])
        assert 'unavailable; continuing in Balmora' in log
        assert 'leads to Balmora, Storage Home' not in log
        disabled = read_save(app / 'test_plugin-disabled.sav')
        assert disabled['cell'] != before['cell'] and disabled['feet'] != before['feet']
        for key in ('name', 'race', 'class', 'birthsign', 'level', 'skill_bonus', 'attr_bonus', 'skill_level_start'):
            assert disabled['stats'][key] == before['stats'][key], key
        assert disabled['inventory'] == before['inventory']
        assert before['mark']['cell'] == before['cell'] and disabled['mark'] == before['mark']
        new_mark = read_save(app / 'test_plugin-new-mark.sav')['mark']
        assert new_mark['cell'] == disabled['cell'] and new_mark['cell'] != before['mark']['cell']
        choose(True)
        play('restored', 'Balmora, Guild of Mages', [
            '3 0 0 0 0 MSG', '.3 0 0 0 0 GOD:2', '.3 0 0 0 0 LOAD:plugin-disabled',
            '.3 0 0 0 0 EXPECT:journal:tt_balur:ge:10', '.3 0 0 0 0 EXPECT:marked:eq:1',
            '.3 0 0 0 0 CAST:recall', '.3 0 0 0 0 EXPECT:cell:Balmora,_Storage_Home',
            '.3 0 0 0 0 EXPECT:refitem:a1x_dwrv_chest00,daedric%dagger:eq:1',
            '.3 0 0 0 0 SAVE:plugin-restored', '.3 0 0 0 0 LOAD:plugin-new-mark',
            '.3 0 0 0 0 GOTO:Balmora,_Guild_of_Mages',
            '5 0 0 0',
            '.3 0 0 0 0 CAST:recall', '.3 0 0 0 0 EXPECT:cell:Balmora',
            '.3 0 0 0 0 SAVE:plugin-new-mark-restored'])
        restored = read_save(app / 'test_plugin-restored.sav')
        assert restored['stats']['name'] == before['stats']['name']
        assert restored['mark'] == before['mark']
        assert read_save(app / 'test_plugin-new-mark-restored.sav')['mark'] == new_mark
        settings = dict(line.split('=', 1) for line in (app / 'settings.txt').read_text().splitlines() if '=' in line)
        assert all(settings[key] == '0' for key in ('mod.accurate_attack', 'mod.balmora_storage_home',
                                                   'mod.restore_magicka_rat', 'mod.pfmr_magicka_regen'))
        print('Plugin save recovery: disabled-cell relocation, dormant Recall mark restored after re-enable, new Mark replaces dormant target, stored dagger/character/inventory/quest/preferences preserved PASS')


if __name__ == '__main__':
    main()
