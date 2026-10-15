#!/usr/bin/env python3
"""Build a deterministic, source-only Remote Pilot bundle without private data."""

import argparse
import hashlib
import json
from pathlib import Path
import zipfile


ROOT = Path(__file__).resolve().parent
FILES = (
    "receiver.py", "presets.py", "plugin_runtime.py", "performance_capture.py", "legacy_transport.py", "capture_api.py", "touch_api.py", "telemetry_api.py",
    "halo_runtime.py", "halo_adapter.py", "build_portable.py",
    "viewer.html", "viewer.js", "viewer.css", "themes.css",
    "README.md", "README_PORTABLE.md", "ADAPTER_API.md",
    "run.cmd", "run.sh",
    "presets/morrowind/manifest.json", "presets/morrowind/theme.css",
    "presets/halo/manifest.json", "presets/halo/theme.css",
    "presets/halo/catalog.json", "presets/halo/adapter.py",
    "presets/example/manifest.json",
)
ARCHIVE_ROOT = "RemotePilot"


def archive_info(name, executable=False):
    info = zipfile.ZipInfo(f"{ARCHIVE_ROOT}/{name}", date_time=(1980, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    info.external_attr = (0o100755 if executable else 0o100644) << 16
    return info


def build(output):
    output = Path(output).resolve()
    payloads = {}
    for name in FILES:
        path = ROOT / name
        if path.is_symlink() or not path.is_file() or not path.resolve().is_relative_to(ROOT):
            raise ValueError(f"Missing or unsafe bundle file: {name}")
        payloads[name] = path.read_bytes()
    manifest = {"format": 1, "presets": ["example", "morrowind", "halo"],
                "files": {name: {"sha256": hashlib.sha256(data).hexdigest(), "size": len(data)}
                          for name, data in sorted(payloads.items())}}
    payloads["bundle-manifest.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode()
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(output.suffix + ".tmp")
    with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in sorted(payloads.items()):
            archive.writestr(archive_info(name, name == "run.sh"), data,
                             compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    temporary.replace(output)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "dist/RemotePilot-portable.zip")
    args = parser.parse_args()
    output = build(args.output)
    print(f"Portable bundle: {output} ({output.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
