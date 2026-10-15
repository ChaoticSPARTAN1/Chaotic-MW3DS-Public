"""A real NPC must recover when StopCombat interrupts its final knockout frames."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-knock-recovery-') as temporary:
        root = Path(temporary)
        (root / '3ds/mw3ds').mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith('_FIXTURE')}
        env.update(NATIVE_SD=str(root), MW3DS_NPC_KNOCK_RECOVERY_FIXTURE=str(ROOT / 'build/modular-goty-world'))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=60)
        print(result.stdout); print(result.stderr)
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('KNOCKRECOVERY\t')]
        assert len(rows) == 6 and result.returncode == 0, (result.returncode, result.stdout)
        assert all(row[2] == '1' for row in rows), [row for row in rows if row[2] != '1']
        log = (root / '3ds/mw3ds/log.txt').read_text()
        assert 'monitor: ' not in log, log[-3000:]
        print('PASS: six real NPC StopCombat, paused-menu, knockout recovery, animation and conversation checks')


if __name__ == '__main__':
    main()
