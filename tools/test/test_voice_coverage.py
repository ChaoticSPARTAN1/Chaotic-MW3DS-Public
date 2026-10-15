"""Optional VoV gaps skip playback; missing required audio still reports errors."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-voice-coverage-') as directory:
        data = Path(directory)
        sound = data / 'snd' / f'{zlib.crc32(b"present.snd") & 63:02x}' / 'present.snd'
        sound.parent.mkdir(parents=True)
        sound.write_bytes(b'SND1' + struct.pack('<II', 16000, 1600) + bytes(3200))
        app = data / 'sd' / '3ds' / 'mw3ds'
        app.mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(MW3DS_VOICE_COVERAGE_FIXTURE=str(data), NATIVE_SD=str(data / 'sd'), NATIVE_DRAW='all')
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT,
                                env=env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, result.stdout + result.stderr
        for check in ['optional_gap_preserves_voice', 'info_text_with_voice', 'legacy_dialogue_text',
                      'captions_with_hidden_hud', 'captions_in_inventory', 'separator_alias_plays']:
            assert f'VOICECOVERAGE\t{check}\t1' in result.stdout, result.stdout
        log = (app / 'log.txt').read_text()
        monitors = [line.split('monitor: ', 1)[1] for line in log.splitlines() if 'monitor: ' in line]
        assert monitors == ['missing voice line vo\\ordinary-missing.mp3', 'missing sound broken.snd'], monitors
        assert 'uncovered line vo\\aiv\\creature\\dwarven ghost_radac\\15051289481993827866.mp3 (text only)' in log
        print('PASS: VoV gaps preserve voice; captions retain INFO/legacy text and draw with HUD hidden or inventory open; required missing audio reports errors')


if __name__ == '__main__':
    main()
