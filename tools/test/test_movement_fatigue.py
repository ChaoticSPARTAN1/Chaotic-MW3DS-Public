"""Real movement, fatigue, Athletics and shared physical run input integration."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-movement-fatigue-') as temporary:
        sd = Path(temporary); (sd / '3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(sd), MW3DS_MOVEMENT_FATIGUE_FIXTURE=str(ROOT / 'build/modular-goty-world'))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=90)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('MOVEFATIGUE\t')]
        assert len(rows) == 24 and result.returncode == 0, result.returncode
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (sd / '3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log[-3000:]
        print(f'PASS: {len(rows)} real movement, fatigue, Athletics, swimming, immobilization and controller checks')


if __name__ == '__main__':
    main()
