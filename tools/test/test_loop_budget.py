"""Ambient sound selection must leave actual DSP channels available for effects."""
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-loop-budget-') as temporary:
        root = Path(temporary)
        sound = root / 'snd' / f'{zlib.crc32(b"loop-budget.snd") & 63:02x}' / 'loop-budget.snd'
        sound.parent.mkdir(parents=True)
        pcm = [int(math.sin(index * 2 * math.pi * 330 / 16000) * 6000) for index in range(16000)]
        sound.write_bytes(b'SND1' + struct.pack('<II', 16000, len(pcm)) + struct.pack('<16000h', *pcm))
        (root / 'sd/3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(root / 'sd'), NATIVE_AUDIO=str(root / 'mixed.wav'),
                   MW3DS_LOOP_BUDGET_FIXTURE=str(root))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=30)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('LOOPBUDGET\t')]
        assert len(rows) == 8 and result.returncode == 0, (result.returncode, result.stdout)
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (root / 'sd/3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log
        print('PASS: eight real DSP loop-budget, tie, replacement and one-shot preservation checks')


if __name__ == '__main__':
    main()
