"""Real actor rendering, spell expiry and script queries for invisibility/chameleon."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    data = Path(os.getenv('MW3DS_MAGIC_VISUAL_DATA', str(ROOT / 'build/modular-goty-world')))
    shots = ROOT / 'build/magic-transparency-native-shots'
    shots.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='mw3ds-magic-visibility-') as directory:
        sd = Path(directory)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(MW3DS_MAGIC_VISUAL_FIXTURE=str(data), NATIVE_SD=str(sd), NATIVE_DRAW='all',
                   MW3DS_MAGIC_VISUAL_SHOTS=str(shots))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT,
                                env=env, capture_output=True, text=True, timeout=90)
        print(result.stdout)
        print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('MAGICVISUAL\t')]
        assert result.returncode == 0 and len(rows) == 26, result.returncode
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (sd / '3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log[-3000:]
        print(f'PASS: {len(rows)} real actor rendering, spell expiry and script query checks; screenshots: {shots}')


if __name__ == '__main__':
    main()
