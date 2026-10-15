"""Unreferenced VoV clips survive conversion and actual native DSP selection."""
import json
from pathlib import Path
import sys
import struct
import tempfile

from test_audio_media import tone, native

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/convert'))
from mwfiles import Archives
from refresh_voice_library import refresh, read_json, section
from textures import shard_dir


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-voice-library-') as directory:
        root = Path(directory); base = root / 'Data Files'; mod = root / 'overlay'; output = root / 'pack'
        base.mkdir(); mod.mkdir(); output.mkdir()
        first = 'Sound/Vo/AIV/Dark Elf/F/unreferenced.mp3'
        second = 'Sound/Vo/AIV/Creature/ghost/unique.mp3'
        tone(base, first, 310); tone(base, second, 510); tone(mod, first, 730)
        (root / 'asset-layers.json').write_text(json.dumps([{'path': str(mod), 'sources': ['voice_mod']}]))
        # Neither clip occurs in a SOUN record, dialogue INFO or Say script.
        alias = first[6:].lower().replace('/', chr(92) * 2)
        (output / 'game.json').write_text(json.dumps({'esp_switches_version': 1, 'audio_media_count': 0,
                                                    'mods': [{'id': 'voice_mod', 'name': 'Voice Mod', 'masters': []}],
                                                    'voices': {'vo/legacy.wav': 'retained.snd', alias: 'retained.snd'}}))
        retained = output / 'snd' / shard_dir('retained.snd') / 'retained.snd'
        retained.parent.mkdir(parents=True); retained.write_bytes(b'SND2' + struct.pack('<II', 16000, 2) + b'\0')
        archive = Archives(bsa_names=(), data_files=base, overlays=[mod])
        receipt = refresh(output, archive, root / 'backup')
        assert receipt['installed_vov_clips'] == receipt['previously_unindexed'] == 2
        assert receipt['new_audio_profiles'] == 1
        voices = section(output, 'voices')
        assert voices['vo/legacy.wav'] == 'retained.snd'
        one = voices['vo\\aiv\\dark elf\\f\\unreferenced.mp3']
        two = voices['vo\\aiv\\creature\\ghost\\unique.mp3']
        names = ['snd/' + one, 'snd/' + two]
        on = native(output, names)[0]
        off = native(output, names, ('voice_mod',))[1]
        assert on['AUDIOMEDIA', names[0]][2] != off['AUDIOMEDIA', names[0]][2]
        assert on['AUDIOMEDIA', names[1]] == off['AUDIOMEDIA', names[1]]
        assert all(on['AUDIOMEDIA', name][1] == '16000' for name in names)
        assert on['AUDIOVOICE', first[6:].lower().replace('/', chr(92))][:3] == on['AUDIOMEDIA', names[0]][:3]
        assert read_json(root / 'backup/game.json')['voices'] == {'vo/legacy.wav': 'retained.snd', alias: 'retained.snd'}
        # Repeating after a same-path replacement refreshes the cache and the profile.
        tone(mod, first, 1290)
        refresh(output, archive, root / 'second-backup')
        changed = native(output, names)[0]
        assert changed['AUDIOMEDIA', names[0]][2] != on['AUDIOMEDIA', names[0]][2]
        assert changed['AUDIOMEDIA', names[1]] == on['AUDIOMEDIA', names[1]]
        print('PASS: unreferenced MP3 clips, retained old voices, source toggle DSP output, 16kHz rate, backups and source replacement')


if __name__ == '__main__':
    main()
