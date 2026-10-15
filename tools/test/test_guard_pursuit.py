"""A distant bounty must not suspend a guard's normal locomotion."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-guard-pursuit-') as temporary:
        root = Path(temporary)
        (root / '3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(root), MW3DS_GUARD_PURSUIT_FIXTURE=str(ROOT / 'build/modular-goty-world'))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=60)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('GUARDPURSUIT\t')]
        assert len(rows) == 6 and result.returncode == 0, (result.returncode, result.stdout)
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (root / '3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log[-3000:]
        print('PASS: six real guard wandering, pursuit animation, arrest and resist checks')


if __name__ == '__main__':
    main()
