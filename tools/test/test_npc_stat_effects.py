"""All NPC stat keys must affect scripts, gameplay, damage, restoration and saves."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-npc-stat-effects-") as temporary:
        root = Path(temporary)
        (root / "3ds/mw3ds").mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if not key.endswith("_FIXTURE")}
        env.update(NATIVE_SD=str(root), MW3DS_NPC_STATS_FIXTURE=str(ROOT / "build/modular-goty-world"))
        result = subprocess.run([ROOT / "build/native/mw3ds-native.exe"], cwd=ROOT, env=env,
                                capture_output=True, text=True, timeout=90)
        print(result.stdout); print(result.stderr)
        rows = [line.split("\t") for line in result.stdout.splitlines() if line.startswith("NPCSTATS\t")]
        failed = [row for row in rows if row[2] != "1"]
        assert len(rows) == 300 and result.returncode == 0 and not failed, (len(rows), result.returncode, failed)
        log = (root / "3ds/mw3ds/log.txt").read_text()
        assert "monitor: " not in log, log[-3000:]
        print("PASS: 300 NPC attribute/skill, gameplay, incoming magic, damage, restore and save checks")


if __name__ == "__main__":
    main()
