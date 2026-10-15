"""Real timed/equipment effects drive attached visuals and rendered actor images."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    shots = ROOT / 'build/continuous-vfx-native-shots'
    shots.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='mw3ds-loop-vfx-') as temporary:
        sd = Path(temporary); (sd / '3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(MW3DS_CONTINUOUS_VFX_FIXTURE=str(ROOT / 'build/continuous-vfx-fixture-data'),
                   MW3DS_CONTINUOUS_VFX_SHOTS=str(shots), NATIVE_SD=str(sd), NATIVE_DRAW='all')
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=90)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('CONTINUOUSVFX\t')]
        assert result.returncode == 0 and len(rows) == 21, result.returncode
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (sd / '3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log[-3000:]
        print(f'PASS: {len(rows)} real continuous visual, spell, equipment, save/reload and rendered image checks')


if __name__ == '__main__':
    main()
