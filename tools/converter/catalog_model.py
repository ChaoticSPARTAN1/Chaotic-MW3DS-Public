"""Source-only reference catalog and conservative default plugin selection."""
from __future__ import annotations

import json
from pathlib import Path
from urllib.parse import urlsplit

CATALOG_FILE = Path(__file__).with_name("default_mods.json")
LINK_HOSTS = {"www.nexusmods.com", "github.com", "help.bethesda.net"}


def valid_link(url: str) -> bool:
    parsed = urlsplit(url)
    return parsed.scheme == "https" and parsed.hostname in LINK_HOSTS and not parsed.username and not parsed.password
COMPATIBILITY = (
    "PROTOTYPE / WORK IN PROGRESS\n\n"
    "The default mod catalog describes the development profile. A separate permitted tester pack "
    "can supply a credited subset; remaining mods need separate downloads. "
    "Supply your own GOTY installation and mod assets. Default selection uses only matching plugins "
    "found in your selected folder. Other installed mods are not automatically carried forward.\n\n"
    "Converted data: ESP/ESM records and supported assets are converted on the PC. Missing masters, "
    "duplicate selections and dependency cycles are rejected. Successful conversion is not a "
    "guarantee that every script, quest or asset works in the game.\n\n"
    "Custom native ports: matching Chaotic engine builds provide selected replacements for mod "
    "features. These are partial implementations, not full OpenMW Lua compatibility. This GUI does "
    "not enable .omwscripts. A reviewed tester pack can request native Impact Effects asset preparation; "
    "other Lua-specific catalogs, sounds or icons are not staged automatically. "
    "Some native features need a separately prepared data pack. Original Lua callbacks, dependencies "
    "and saved state may still need adapter work.\n\n"
    "Unreviewed mods: there is no comprehensive per-mod compatibility scanner yet. Unsupported "
    "script functions or engine features may only fail during gameplay. Test a separate save copy.\n\n"
    "Packaging: the selected trusted CIA is copied unchanged, not rebuilt. It must match the data "
    "and features you want. Output is a new folder; failed conversion is not marked ready. The GUI "
    "does not install to the SD card or replace your running game."
)


def load_catalog() -> list[dict]:
    data = json.loads(CATALOG_FILE.read_text(encoding="utf-8"))
    rows = data["mods"]
    names = set()
    for row in rows:
        name = row["filename"]
        if Path(name).name != name or "/" in name or "\\" in name or name.casefold() in names:
            raise ValueError("Invalid or duplicate catalog filename")
        names.add(name.casefold())
        if row["kind"] not in ("plugin", "lua") or not isinstance(row["default"], bool):
            raise ValueError("Invalid mod catalog entry")
        for key in ("name", "transfer", "coverage", "limits"):
            if not isinstance(row[key], str) or not row[key]:
                raise ValueError("Incomplete mod catalog entry")
        for key in ("source_url", "download_url", "permissions_url"):
            if not valid_link(row.get(key, "")):
                raise ValueError("Invalid catalog link")
    return rows


def scan_sources(folder: Path | None) -> dict[str, list[Path]]:
    found: dict[str, list[Path]] = {}
    if folder is None:
        return found
    if not folder.is_dir():
        raise ValueError("Choose an existing unpacked mods folder")
    for path in sorted(folder.rglob("*"), key=lambda path: str(path).casefold()):
        if path.is_symlink() or not path.is_file() or path.suffix.casefold() not in {".esp", ".esm", ".omwscripts"}:
            continue
        found.setdefault(path.name.casefold(), []).append(path)
    return found


def default_plugins(rows: list[dict], sources: dict[str, list[Path]]) -> list[str]:
    # Preserve the reference profile order, with masters resolved by create_pack.
    # Missing sources, Lua entries and ambiguous duplicates never become selected.
    return [sources[row["filename"].casefold()][0].name for row in rows
            if row["default"] and row["kind"] == "plugin"
            and len(sources.get(row["filename"].casefold(), [])) == 1]


def source_status(row: dict, sources: dict[str, list[Path]], scanned: bool) -> str:
    count = len(sources.get(row["filename"].casefold(), []))
    if not scanned:
        return "Choose mods folder"
    if count > 1:
        return "Multiple copies — review"
    if not count:
        return "Not supplied"
    if row["kind"] == "lua":
        return "Found; Lua not enabled"
    return "Found locally"
