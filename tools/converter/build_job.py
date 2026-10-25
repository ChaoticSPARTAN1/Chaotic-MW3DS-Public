"""Local GOTY conversion and installation-folder assembly; no network operations."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[2]
TITLE = "Chaotic MW3DS Converter"
MAIN_TITLE = "000400000F3D5000"


def state_dir() -> Path:
    base = Path(os.environ.get("LOCALAPPDATA", Path.home() / ".local" / "share"))
    result = base / TITLE
    # Settings must never land in a checkout, even with a custom environment.
    if any((parent / ".git").exists() for parent in (result, *result.parents)):
        raise ValueError("Local application storage must be outside a Git checkout")
    result.mkdir(parents=True, exist_ok=True)
    return result


def digest(path: Path) -> str:
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def home_icon_ppm(path: Path) -> bytes:
    """Read and untile the actual 48-pixel HOME icon without loading the CIA."""
    with path.open("rb") as handle:
        head = handle.read(32)
        if len(head) != 32:
            raise ValueError("Invalid CIA header")
        header, kind, _, cert, ticket, tmd, _, content_size = struct.unpack("<IHHIIIIQ", head)
        if header != 0x2020 or kind or not all((cert, ticket, tmd, content_size)):
            raise ValueError("Invalid CIA header")
        start = sum((n + 63) & ~63 for n in (header, cert, ticket, tmd))
        if start + content_size > path.stat().st_size:
            raise ValueError("Truncated CIA content")
        handle.seek(start)
        ncch = handle.read(512)
        if len(ncch) != 512 or ncch[0x100:0x104] != b"NCCH" or not ncch[0x18F] & 4:
            raise ValueError("Expected a readable homebrew CIA")
        offset, length = (n * 512 for n in struct.unpack_from("<II", ncch, 0x1A0))
        if offset < 512 or length < 512 or offset + length > content_size:
            raise ValueError("Invalid ExeFS bounds")
        handle.seek(start + offset)
        table = handle.read(512)
        for i in range(10):
            if table[i * 16:i * 16 + 8].rstrip(b"\0") != b"icon":
                continue
            off, count = struct.unpack_from("<II", table, i * 16 + 8)
            if count != 0x36C0 or off + count > length - 512:
                raise ValueError("Invalid HOME icon bounds")
            handle.seek(start + offset + 512 + off)
            icon = handle.read(count)
            expected = table[0xC0 + (9 - i) * 32:0xE0 + (9 - i) * 32]
            if hashlib.sha256(icon).digest() != expected or icon[:4] != b"SMDH":
                raise ValueError("HOME icon checksum failed")
            rgb = bytearray()
            for y in range(48):
                for x in range(48):
                    morton = sum(((x >> bit) & 1) << (2 * bit) |
                                 ((y >> bit) & 1) << (2 * bit + 1) for bit in range(3))
                    pixel = ((y // 8) * 6 + x // 8) * 64 + morton
                    value = struct.unpack_from("<H", icon, 0x24C0 + pixel * 2)[0]
                    r, g, b = (value >> 11) & 31, (value >> 5) & 63, value & 31
                    rgb.extend(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
            return b"P6\n48 48\n255\n" + rgb
    raise ValueError("The selected CIA has no HOME icon")


def cia_info(path: Path) -> dict:
    """Validate the main application's readable ExeFS and retain its artwork hashes.

    This checks structure and payload hashes, not an official signature or provenance.
    The selected binary must still come from a build the user trusts.
    """
    size = path.stat().st_size
    if not 0x2020 <= size <= 512 * 1024 * 1024:
        raise ValueError("Choose a complete main-build CIA (maximum 512 MiB)")
    with path.open("rb") as handle:
        header = handle.read(32)
        head, kind, _, cert, ticket, tmd, _, content_size = struct.unpack("<IHHIIIIQ", header)
        if head != 0x2020 or kind != 0 or not all((cert, ticket, tmd, content_size)):
            raise ValueError("Invalid CIA header")
        align = lambda n: (n + 63) & ~63
        start = sum(align(n) for n in (head, cert, ticket, tmd))
        if start + content_size > size:
            raise ValueError("Truncated CIA content")
        handle.seek(start)
        ncch = handle.read(512)
        if ncch[0x100:0x104] != b"NCCH" or not ncch[0x18F] & 4:
            raise ValueError("Expected an unencrypted homebrew application")
        title = f"{struct.unpack_from('<Q', ncch, 0x118)[0]:016X}"
        if title != MAIN_TITLE:
            raise ValueError("Select the main MW3DS build, not a separate test title")
        offset, length = (v * 512 for v in struct.unpack_from("<II", ncch, 0x1A0))
        if length < 512 or offset < 512 or offset + length > content_size:
            raise ValueError("Invalid ExeFS bounds")
        handle.seek(start + offset)
        exefs_header = handle.read(512)
        hashes = {}
        for index in range(10):
            name = exefs_header[index * 16:index * 16 + 8].rstrip(b"\0").decode("ascii")
            if not name:
                continue
            off, count = struct.unpack_from("<II", exefs_header, index * 16 + 8)
            if count > length - 512 or off > length - 512 - count:
                raise ValueError("Invalid ExeFS entry bounds")
            handle.seek(start + offset + 512 + off)
            remaining, hasher = count, hashlib.sha256()
            while remaining:
                chunk = handle.read(min(remaining, 1024 * 1024))
                if not chunk:
                    raise ValueError("Truncated ExeFS file")
                hasher.update(chunk)
                remaining -= len(chunk)
            expected = exefs_header[0xC0 + (9 - index) * 32:0xE0 + (9 - index) * 32]
            if hasher.digest() != expected:
                raise ValueError("CIA payload checksum failed")
            hashes[name] = hasher.hexdigest()
        if not {"icon", "banner", ".code"} <= hashes.keys():
            raise ValueError("CIA is missing code or HOME artwork")
    return {"title_id": title, "sha256": digest(path), "exefs_sha256": hashes}


def redact(text: str, replacements: dict[str, str]) -> str:
    for value, label in sorted(replacements.items(), key=lambda item: -len(item[0])):
        if value:
            text = re.sub(re.escape(value), lambda _: label, text, flags=re.IGNORECASE)
            text = re.sub(re.escape(value.replace("\\", "/")), lambda _: label, text,
                          flags=re.IGNORECASE)
    text = re.sub(r"(?i)[a-z]:[\\/](?:users|documents and settings)[\\/][^\s\n\"<>]+",
                  "<LOCAL-PATH>", text)
    text = re.sub(r"(?i)(?:https?://)[^\s]+", "<URL>", text)
    return text


def validate_destination(output: Path) -> Path:
    output = output.expanduser().resolve()
    if output.exists():
        raise ValueError("Choose a NEW output folder; existing folders are never overwritten")
    if any((parent / ".git").exists() for parent in (output, *output.parents)):
        raise ValueError("Choose an output folder outside every Git checkout")
    return output


def assemble(data: Path, cia: Path, output: Path, info: dict) -> None:
    """Only publish READY after both the data copy and exact CIA copy succeed."""
    output = validate_destination(output)
    if (data / "INCOMPLETE.txt").exists() or any(not (data / name).is_file() for name in
            ("READY.txt", "game.json", "load-order.json", "game_objects_0.json", "cells/skel_0.skl")):
        raise ValueError("The data pack has not completed conversion")
    if any(path.is_symlink() for path in data.rglob("*")):
        raise ValueError("Data packs containing symbolic links cannot be packaged")
    if digest(cia) != info["sha256"]:
        raise ValueError("Selected CIA changed after validation")
    output.mkdir(parents=True, exist_ok=False)
    incomplete = output / "INCOMPLETE.txt"
    incomplete.write_text("Assembly unfinished. Do not install.\n", encoding="utf-8")
    shutil.copytree(data, output / "3ds" / "mw3ds" / "data")
    (output / "cias").mkdir()
    target = output / "cias" / "MW3DS-Latest.cia"
    shutil.copyfile(cia, target)
    if digest(target) != info["sha256"]:
        raise ValueError("Installer copy checksum failed")
    # No input paths, username, machine name, network details, or timestamps.
    receipt = {"converter": TITLE, "installer": "cias/MW3DS-Latest.cia",
               "data": "3ds/mw3ds/data", **info}
    (output / "package.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    (output / "READY.txt").write_text(
        "Local installation package. Contains owned game/mod assets; do not upload.\n"
        "Copy 3ds and cias to your SD root, then install cias/MW3DS-Latest.cia.\n",
        encoding="utf-8")
    incomplete.unlink()


def run_job(game: Path, mods: Path | None, cia: Path, output: Path,
            plugin_names: list[str], modular: bool, log) -> Path:
    game = game.expanduser().resolve()
    sys.path.insert(0, str(ROOT / "tools" / "convert"))
    # The converter's settings module initializes on import. A fresh PC has no
    # .env yet: use the chosen GOTY folder instead of aborting the GUI worker.
    previous_game = os.environ.get("MW3DS_MORROWIND_DIR")
    os.environ["MW3DS_MORROWIND_DIR"] = str(game)
    try:
        import create_pack
    finally:
        if previous_game is None:
            os.environ.pop("MW3DS_MORROWIND_DIR", None)
        else:
            os.environ["MW3DS_MORROWIND_DIR"] = previous_game
    output = validate_destination(output)
    create_pack.game_files(game)
    state = state_dir()
    if mods is None:
        mods = state / "empty-mods"
        mods.mkdir(exist_ok=True)
    mods = mods.expanduser().resolve()
    if not mods.is_dir():
        raise ValueError("The selected mod folder does not exist")
    plugins, _ = create_pack.catalog(mods)
    numbers = []
    for name in plugin_names:
        matches = [i + 1 for i, path in enumerate(plugins) if path.name.casefold() == name.casefold()]
        if len(matches) != 1:
            raise ValueError(f"Plugin is missing or ambiguous: {name}")
        if matches[0] in numbers:
            raise ValueError("Duplicate plugin selection")
        numbers.append(matches[0])
    log("Checking installer structure, code and embedded HOME artwork…")
    info = cia_info(cia)
    log("Main build verified. Existing CIA artwork and audio will be preserved.")
    name = "converter-" + uuid.uuid4().hex[:12]
    packs = state / "packs"
    environment = os.environ.copy()
    environment["MW3DS_PACKS_DIR"] = str(packs)
    environment["MW3DS_MORROWIND_DIR"] = str(game)
    interpreter = Path(sys.executable)
    if os.name == "nt" and interpreter.name.casefold() == "pythonw.exe":
        interpreter = interpreter.with_name("python.exe")
    command = [str(interpreter), "-u", str(ROOT / "tools/convert/create_pack.py"),
               "--game-dir", str(game), "--mods-dir", str(mods), "--name", name,
               "--plugins", ",".join(map(str, numbers)) or "none", "--lua", "none",
               "--modular-esps" if modular else "--no-modular-esps", "--yes"]
    replacements = {str(game): "<GOTY>", str(mods): "<MODS>", str(state): "<LOCAL-STATE>",
                    str(ROOT): "<PROJECT>", str(Path.home()): "<HOME>", str(output): "<OUTPUT>"}
    log("Converting Morrowind + Tribunal + Bloodmoon. This can take a while.")
    with subprocess.Popen(command, cwd=ROOT, env=environment, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                          creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0) as process:
        assert process.stdout is not None
        for line in process.stdout:
            log(redact(line.rstrip(), replacements))
        if process.wait():
            raise ValueError("Conversion failed. Check the local conversion log; nothing was marked ready.")
    data = packs / name / "data"
    for asset_root in (mods, mods / "Data Files"):
        marker = asset_root / "native-ports.json"
        if not marker.is_file():
            continue
        ports = json.loads(marker.read_text(encoding="utf-8"))
        if ports.get("version") != 1 or ports.get("ports") != ["impact-effects"]:
            raise ValueError("Unrecognized native data preparation request")
        incomplete = data / "INCOMPLETE.txt"
        incomplete.write_text("Preparing bundled native mod assets. Do not install.\n", encoding="utf-8")
        log("Preparing credited native Impact Effects assets; original OpenMW Lua stays disabled…")
        command = [str(interpreter), "-u", str(ROOT / "tools/convert/stage_impact.py"),
                   "--data-files", str(asset_root), "--out", str(data), "--game-dir", str(game)]
        with subprocess.Popen(command, cwd=ROOT, env=environment, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                              creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0) as process:
            for line in process.stdout:
                log(redact(line.rstrip(), replacements))
            if process.wait():
                raise ValueError("Native mod asset preparation failed; installation output was not created")
        if not (data / "impact-effects.json").is_file():
            raise ValueError("Native Impact Effects metadata was not created")
        incomplete.unlink()
        info["native_ports"] = ["impact-effects"]
        break
    log("Assembling SD folders and checking the installer copy…")
    assemble(data, cia, output, info)
    return output
