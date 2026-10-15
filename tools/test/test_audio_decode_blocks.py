"""Compare block ADPCM decoding against audioop at block edges and long odd clips."""
import audioop
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-audio-blocks-') as temporary:
        root = Path(temporary)
        (root / 'sd/3ds/mw3ds').mkdir(parents=True)
        expected = {}
        for count, legacy in [(1, False), (8191, False), (8192, False), (8193, False),
                              (258299, False), (1, True), (8193, True), (258299, True)]:
            name = f'blocks-{count}-{int(legacy)}.snd'
            packed = bytes((index * 37 + 11) & 255 for index in range((count + 1) // 2))
            if legacy:
                packed = packed[:-1]
            path = root / 'snd' / f'{zlib.crc32(name.encode()) & 63:02x}' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'SND2' + struct.pack('<II', 16000, count) + packed)
            pcm, _ = audioop.adpcm2lin(packed + (b'\0' if legacy else b''), 2, None)
            expected['snd/' + name] = (count, 16000, fnv(pcm[:count * 2]))
        (root / 'game.json').write_text(json.dumps({'cell': 'Test', 'audio_media_count': 0,
                                                   'sounds': {}, 'voices': {}, 'music': []}))
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(MW3DS_AUDIO_MEDIA_FIXTURE=str(root), MW3DS_AUDIO_LOGICAL_NAMES=','.join(expected),
                   NATIVE_SD=str(root / 'sd'), NATIVE_AUDIO=str(root / 'capture.wav'))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, result.stdout + result.stderr
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('AUDIOMEDIA\t')]
        assert len(rows) == len(expected) * 3, result.stdout
        for _, state, name, samples, rate, checksum, duration in rows:
            assert (int(samples), int(rate), int(checksum)) == expected[name], (state, name, samples, rate, checksum)
        log = (root / 'sd/3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log
        print(f'PASS: {len(rows)} actual DSP PCM checks match audioop across ADPCM block boundaries, long odd clips and legacy missing bytes')


if __name__ == '__main__':
    main()
