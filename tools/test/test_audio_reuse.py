"""Saturated DSP effects reuse must preserve speech, loops and replacement ownership."""
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave
import zlib

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-audio-reuse-') as temporary:
        root = Path(temporary)
        (root / 'sd/3ds/mw3ds').mkdir(parents=True)
        for name, frequency in [('loop.snd', 220), ('voice.snd', 330), ('effect.snd', 440), ('replacement.snd', 550)]:
            samples = [int(math.sin(index * 2 * math.pi * frequency / 16000) * 6000) for index in range(16000)]
            path = root / 'snd' / f'{zlib.crc32(name.encode()) & 63:02x}' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'SND1' + struct.pack('<II', 16000, len(samples)) + struct.pack('<16000h', *samples))
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(root / 'sd'), NATIVE_AUDIO=str(root / 'capture.wav'), MW3DS_AUDIO_REUSE_FIXTURE=str(root))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=30)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('AUDIOREUSE\t')]
        assert len(rows) == 10 and result.returncode == 0, (result.returncode, result.stdout)
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        with wave.open(str(root / 'capture.wav'), 'rb') as audio:
            pcm = audio.readframes(audio.getnframes())
        values = struct.unpack('<' + 'h' * (len(pcm) // 2), pcm)
        rms = math.sqrt(sum(value * value for value in values) / len(values))
        assert rms > 1000, rms
        log = (root / 'sd/3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log
        print(f'PASS: ten saturated-channel and stale-handle checks; replacement PCM remains audible (RMS {rms:.1f})')


if __name__ == '__main__':
    main()
