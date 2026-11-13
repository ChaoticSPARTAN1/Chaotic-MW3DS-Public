"""Publish converter files only after their writers have completed."""
import json
import tempfile
from pathlib import Path


def write_bytes(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.mw3ds-', dir=path.parent) as tmp:
        output = Path(tmp) / path.name
        output.write_bytes(data)
        output.replace(path)


def write_json(path, value, **kwargs):
    write_bytes(path, json.dumps(value, **kwargs).encode('utf-8'))
