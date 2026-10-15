"""Real converted texture bytes selected by the game's loader and shared cache."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/convert"))
from mwfiles import Archives  # noqa: E402
import textures  # noqa: E402


def picture(directory, name, colour):
    file = directory / "textures" / name
    file.parent.mkdir(parents=True, exist_ok=True)
    Image.new("RGB", (32, 32), colour).save(file)


def run(out, disabled, expected_code=0):
    environment = os.environ.copy()
    environment.update(MW3DS_TEXTURE_VARIANT_FIXTURE=out.as_posix(),
                       MW3DS_DISABLED_ESP_IDS=",".join(disabled), NATIVE_DRAW="1")
    result = subprocess.run([ROOT / "build/native/mw3ds-native.exe"], cwd=ROOT,
                            env=environment, capture_output=True, text=True, timeout=30)
    assert result.returncode == expected_code, result.stdout + result.stderr
    return [line.split("\t") for line in result.stdout.splitlines() if line.startswith("TEXTURE\t")]


def main():
    with tempfile.TemporaryDirectory(prefix="mw3ds-texture-variants-") as temp:
        root = Path(temp).resolve()
        base, a, b, shared = (root / name for name in ("Data Files", "A", "B", "shared"))
        for directory in (base, a, b, shared):
            directory.mkdir()
        for directory, colour in ((base, "red"), (a, "green"), (b, "blue")):
            picture(directory, "over.png", colour)
        picture(a, "added.png", "yellow")
        picture(shared, "shared.png", "magenta")
        (root / "asset-layers.json").write_text(json.dumps([
            {"path": str(a), "sources": ["a"]}, {"path": str(b), "sources": ["b"]},
            {"path": str(shared), "sources": ["a", "b"]}]), encoding="utf-8")
        archive = Archives(data_files=base, overlays=[a, b, shared])
        out = root / "out"
        with patch.object(textures, "OUT", out), patch.object(textures, "CACHE", root / "cache.json"):
            collection = textures.TextureSet(archive, 32)
            over = collection.request("textures\\over.png", 32, False)
            added = collection.request("textures\\added.png", 32, False)
            shared_name = collection.request("textures\\shared.png", 32, False)
            stats = collection.encode(modular=True)
            rows = {row["id"]: row for row in stats["variants"]}
            assert len(rows) == 3 and stats["encoded"] == 5, stats
            assert len(rows[over]["versions"]) == 3
            assert collection.encode(modular=True)["encoded"] == 0
        (out / "game.json").write_text(json.dumps({"cell": "Test", "chargen": False}), encoding="utf-8")
        # Exercise the bounded part-file loader, including a shared provider row.
        (out / "game_texture_variants_0.json").write_text(json.dumps({"texture_variants": [
            rows[over], rows[added]]}), encoding="utf-8")
        part1 = out / "game_texture_variants_1.json"
        part1.write_text(json.dumps({"texture_variants": [rows[shared_name]]}), encoding="utf-8")
        checksums = []
        for disabled in ((), ("a",), ("b",), ("a", "b")):
            output = run(out, disabled)
            assert len(output) == 9, output
            passes = [{line[2]: line[3:] for line in output if line[1] == str(index)} for index in range(3)]
            assert passes[0] == passes[2], passes
            selected = passes[1]
            choice = 0 if len(disabled) == 2 else 1 if "b" in disabled else 2
            assert selected[over][0] == rows[over]["versions"][choice]["file"], selected
            assert selected[over][1] == "1", selected
            assert selected[added][1] == ("0" if "a" in disabled else "1"), selected
            assert selected[shared_name][1] == ("0" if len(disabled) == 2 else "1"), selected
            if "a" in disabled:
                assert selected[added][0] == "" and selected[added][2] == "0", selected
            checksums.append(selected[over][2])
        # Blue stays selected with A off; green and red are distinct loaded bytes.
        assert checksums[0] == checksums[1] and len(set(checksums)) == 3, checksums
        earlier_file = rows[over]["versions"][1]["file"]
        earlier = out / "tex" / textures.shard_dir(earlier_file) / earlier_file
        data = earlier.read_bytes()
        earlier.unlink()
        run(out, ("b",), expected_code=2)
        run(out, ())  # an unused missing alternative does not change the current choice
        earlier.write_bytes(b"bad")
        run(out, ("b",), expected_code=6)
        earlier.write_bytes(data)
        broken = {**rows[shared_name], "versions": [{"sources": ["a"], "file": "../escape.t3x"}]}
        part1.write_text(json.dumps({"texture_variants": [broken]}), encoding="utf-8")
        run(out, (), expected_code=2)
        # A broken owned source fails conversion instead of hiding behind stale output.
        (b / "textures/over.png").write_bytes(b"not an image")
        with patch.object(textures, "OUT", out), patch.object(textures, "CACHE", root / "cache.json"):
            try:
                collection.encode(modular=True)
                raise AssertionError("Invalid owned texture source was accepted")
            except RuntimeError:
                pass
    print("source texture files, all four ESP choices, shared ownership, cache reload and invalid assets PASS")


if __name__ == "__main__":
    main()
