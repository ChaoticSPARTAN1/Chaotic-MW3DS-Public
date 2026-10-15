"""Real vanilla/Storage Home enchantments, saved resistance, and shared 3DS input."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
DATA = Path(os.getenv('MW3DS_EQUIPMENT_DATA', str(ROOT / 'build/modular-goty-world')))


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-equipment-') as directory:
        sd = Path(directory)
        (sd / '3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(sd), MW3DS_EQUIPMENT_EFFECTS_FIXTURE=str(DATA), NATIVE_DRAW='0')
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT,
                                env=env, capture_output=True, text=True, timeout=90)
        print(result.stdout)
        print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('EQUIPMENT\t')]
        assert len(rows) == 64, (len(rows), result.stdout[-3000:])
        assert result.returncode == 0 and all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        print(f'PASS: {len(rows)} equipment, save, spell and physical controller checks')


if __name__ == '__main__':
    main()
