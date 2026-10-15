"""Exercise real cache eviction while an exterior stream owns its references."""

import argparse
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/native/mw3ds-native.exe")
    args = parser.parse_args()
    env = os.environ.copy()
    env["MW3DS_STREAM_REF_RETENTION_FIXTURE"] = "1"
    result = subprocess.run([args.exe.resolve()], cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    assert "STREAMREFS PASS:" in result.stdout, result.stdout
    print(result.stdout.strip())


if __name__ == "__main__":
    main()
