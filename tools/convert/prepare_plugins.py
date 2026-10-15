"""Stage an ordered set of TES3 plugins for MW3DS's existing converter.

The game installation is read only. A private Morrowind.esm contains the ordered
records, resolved CELL references, and remapped expansion land textures. This is
a build-time bridge; the 3DS executable does not read raw ESP/ESM files yet.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import re
import shutil
import struct
import sys
from collections import OrderedDict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mwfiles import Record, read_records  # noqa: E402


def cell_key(record: Record):
    data = record.get("DATA")
    if data is None or len(data) < 12:
        raise ValueError(f"CELL has no grid data: {record.id!r}")
    return record.id.casefold() if struct.unpack_from("<I", data)[0] & 1 else struct.unpack_from("<ii", data, 4)


def split_cell(record: Record):
    header, refs, current = [], [], None
    for tag, data in record.subs:
        if tag in ("MVRF", "CNDT"):
            # These mark movements into another CELL. The resolved destination
            # reference is stored under that destination's FRMR block.
            continue
        if tag == "FRMR":
            current = [(tag, data)]
            refs.append(current)
        elif current is None:
            header.append((tag, data))
        else:
            current.append((tag, data))
    return header, refs


def extract_cell_moves(record: Record):
    """Separate TES3 MVRF/CNDT reference moves from ordinary CELL edits."""
    header, refs, moves, current, pending = [], [], [], None, None
    for tag, data in record.subs:
        if tag == "MVRF":
            if pending is not None:
                raise ValueError(f"CELL {record.id}: incomplete moved reference")
            pending = [data, None]
            current = None
        elif tag == "CNDT" and pending is not None:
            pending[1] = struct.unpack("<ii", data)
        elif tag == "FRMR":
            current = [(tag, data)]
            if pending is not None:
                if pending[1] is None or pending[0] != data:
                    raise ValueError(f"CELL {record.id}: invalid MVRF/CNDT/FRMR sequence")
                moves.append((pending[1], current))
                pending = None
            else:
                refs.append(current)
        elif current is None:
            header.append((tag, data))
        else:
            current.append((tag, data))
    if pending is not None:
        raise ValueError(f"CELL {record.id}: incomplete moved reference")
    return Record(record.tag, record.flags, header + [item for block in refs for item in block]), moves


def encode_record(record: Record) -> bytes:
    body = b"".join(tag.encode("latin-1") + struct.pack("<I", len(data)) + data
                    for tag, data in record.subs)
    return record.tag.encode("latin-1") + struct.pack("<3I", len(body), 0, record.flags) + body


def tag_record(record: Record, mod_id: str) -> Record:
    """Carry the source ESP through conversion for future record-level switches."""
    if not mod_id or record.tag == "CELL":
        return record  # CELL references have their own MWMD; a CELL may contain many sources.
    return Record(record.tag, record.flags, record.subs + [("MWMD", mod_id.encode("ascii") + b"\0")])


def masters(path: Path) -> list[str]:
    header = next(read_records(path, {"TES3"}), None)
    if header is None:
        raise ValueError(f"No TES3 header: {path}")
    return [data.split(b"\0", 1)[0].decode("latin-1") for tag, data in header.subs if tag == "MAST"]


def plugin_id(name: str) -> str:
    """Stable, SD-safe provenance for an ESP without an explicit native mod id."""
    stem = re.sub(r"[^a-z0-9]+", "_", Path(name).stem.casefold()).strip("_")[:32] or "plugin"
    digest = hashlib.sha256(name.casefold().encode("utf-8")).hexdigest()[:8]
    return f"esp_{stem}_{digest}"


def remap_land(record: Record, offset: int) -> Record:
    if not offset:
        return record
    subs = []
    for tag, data in record.subs:
        if tag == "VTEX":
            values = list(struct.unpack(f"<{len(data) // 2}H", data))
            data = struct.pack(f"<{len(values)}H", *(v + offset if v else 0 for v in values))
        subs.append((tag, data))
    return Record(record.tag, record.flags, subs)


def remap_ltex(record: Record, offset: int) -> Record:
    if not offset:
        return record
    subs = [(tag, struct.pack("<i", struct.unpack("<i", data)[0] + offset) if tag == "INTV" else data)
            for tag, data in record.subs]
    return Record(record.tag, record.flags, subs)


class ReferenceHistory:
    """Keep the earlier CELL reference blocks lost by the merged ESM."""

    def __init__(self):
        self.active = {}
        self.versions = OrderedDict()

    @staticmethod
    def identity(cell, key):
        place = f"g:{cell[0]}:{cell[1]}" if isinstance(cell, tuple) else f"n:{cell}"
        return f"{place}:{key:08x}"

    @staticmethod
    def version(cell, block, source=None):
        if source is None:
            sources = [data.split(b"\0", 1)[0].decode("ascii") for tag, data in block if tag == "MWMD"]
            source = sources[-1] if sources else ""
        return {"source": source,
                "cell": list(cell) if isinstance(cell, tuple) else cell,
                "deleted": any(tag == "DELE" for tag, _ in block),
                "subs": [[tag, base64.b64encode(data).decode("ascii")] for tag, data in block]}

    def changed(self, cell, key, before, after, source):
        lookup = (cell, key)
        identity = self.active.get(lookup, self.identity(cell, key))
        chain = self.versions.setdefault(identity, [])
        if not chain and before is not None:
            chain.append(self.version(cell, before))
        chain.append(self.version(cell, after, source))
        self.active[lookup] = identity

    def moved(self, source_cell, target_cell, key, before, after, source):
        lookup = (source_cell, key)
        identity = self.active.pop(lookup, self.identity(source_cell, key))
        chain = self.versions.setdefault(identity, [])
        if not chain:
            chain.append(self.version(source_cell, before))
        chain.append(self.version(target_cell, after, source))
        self.active[(target_cell, key)] = identity

    def export(self):
        return [{"id": identity, "versions": chain} for identity, chain in self.versions.items()
                if len(chain) > 1]


class CellHeaderHistory:
    """Retain the CELL lighting, region, water and flag versions before merging."""

    def __init__(self):
        self.versions = OrderedDict()
        self.sources = {}

    @staticmethod
    def snapshot(source, flags, header):
        return {"source": source, "flags": flags,
                "subs": [[tag, base64.b64encode(data).decode("ascii")] for tag, data in header]}

    def changed(self, location, before, flags, header, source):
        # NAM0 is the editor's reference count. Ref-only ESPs rewrite it even
        # though the CELL's ambient, region, water and flags did not change.
        header = [(tag, data) for tag, data in header if tag != "NAM0"]
        if before is None:
            self.versions[location] = [self.snapshot(source, flags, header)]
            self.sources[location] = source
            return
        old_header, old_flags = before
        old_header = [(tag, data) for tag, data in old_header if tag != "NAM0"]
        if old_header == header and old_flags == flags:
            return
        chain = self.versions.setdefault(location, [])
        if not chain:
            chain.append(self.snapshot(self.sources.get(location, ""), old_flags, old_header))
        chain.append(self.snapshot(source, flags, header))
        self.sources[location] = source

    def export(self):
        return [{"cell": list(location) if isinstance(location, tuple) else location, "versions": chain}
                for location, chain in self.versions.items()
                if any(version["source"] for version in chain)]


def merge_cell(base: Record | None, overlay: Record, source: str, master_names: list[str],
               origins: dict[str, dict[int, int]], mod_id: str = "",
               history: ReferenceHistory | None = None,
               header_history: CellHeaderHistory | None = None) -> Record:
    old_header, old_refs = split_cell(base) if base else ([], [])
    new_header, new_refs = split_cell(overlay)
    # Most plugin CELL headers repeat only NAME and DATA. Keep the base's
    # unmentioned region/lighting, and let the later file change stated fields.
    header = OrderedDict(old_header)
    header.update(new_header)
    refs = OrderedDict((struct.unpack("<I", block[0][1])[0], block) for block in old_refs)
    location = cell_key(overlay)
    if header_history is not None:
        header_history.changed(location, (old_header, base.flags) if base else None,
                               overlay.flags, list(header.items()), mod_id)
    next_ref = max([0x100000, *refs.keys()]) + 1
    local_refs = origins.setdefault(source.casefold(), {})
    for block in new_refs:
        value = struct.unpack("<I", block[0][1])[0]
        master_index, local_id = value >> 24, value & 0xFFFFFF
        if master_index:
            if master_index > len(master_names):
                raise ValueError(f"{source}: reference {value:#x} names an absent master")
            origin = master_names[master_index - 1].casefold()
            key = origins.get(origin, {}).get(local_id)
            if key is None or key not in refs:
                raise ValueError(f"{source}: missing {origin} reference {local_id:#x} in {cell_key(overlay)}")
        else:
            key = local_refs.get(local_id)
            if key is None:
                key = next_ref
                next_ref += 1
                local_refs[local_id] = key
        normalized = [("FRMR", struct.pack("<I", key))] + block[1:]
        if mod_id:
            normalized.append(("MWMD", mod_id.encode("ascii") + b"\0"))
        if history is not None:
            history.changed(location, key, refs.get(key), normalized, mod_id)
        refs[key] = normalized
    return Record("CELL", overlay.flags, list(header.items()) + [item for block in refs.values() for item in block])


def apply_cell_moves(cells: dict, origins: dict, changed: OrderedDict, source_key, moves,
                     source: str, master_names: list[str], mod_id: str,
                     history: ReferenceHistory | None = None):
    """Move references between exterior cells while preserving their master ref numbers."""
    src_header, src_blocks = split_cell(cells[source_key])
    source_refs = OrderedDict((struct.unpack("<I", block[0][1])[0], block) for block in src_blocks)
    for target, block in moves:
        value = struct.unpack("<I", block[0][1])[0]
        master_index, local_id = value >> 24, value & 0xFFFFFF
        if not master_index or master_index > len(master_names):
            raise ValueError(f"{source}: invalid moved reference {value:#x}")
        origin_name = master_names[master_index - 1].casefold()
        key = origins.get(source_key, {}).get(origin_name, {}).get(local_id)
        if key is None or key not in source_refs:
            raise ValueError(f"{source}: moved reference {value:#x} missing from {source_key}")
        before = source_refs.pop(key)
        dest = cells.get(target)
        if dest is None:
            raise ValueError(f"{source}: moved reference destination {target} has no CELL")
        dest_header, dest_blocks = split_cell(dest)
        dest_refs = OrderedDict((struct.unpack("<I", item[0][1])[0], item) for item in dest_blocks)
        if key in dest_refs:
            raise ValueError(f"{source}: moved reference {value:#x} already in {target}")
        normalized = [("FRMR", struct.pack("<I", key))] + block[1:]
        if mod_id:
            normalized.append(("MWMD", mod_id.encode("ascii") + b"\0"))
        if history is not None:
            history.moved(source_key, target, key, before, normalized, mod_id)
        dest_refs[key] = normalized
        cells[target] = Record("CELL", dest.flags, dest_header + [item for items in dest_refs.values() for item in items])
        changed[target] = cells[target]
        origins.setdefault(target, {}).setdefault(origin_name, {})[local_id] = key
    cells[source_key] = Record("CELL", cells[source_key].flags,
                               src_header + [item for items in source_refs.values() for item in items])
    changed[source_key] = cells[source_key]


def link_original_assets(base: Path, out: Path):
    for source in [base / "Morrowind.ini", *(base / "Data Files").rglob("*")]:
        if not source.is_file() or source.name.casefold() == "morrowind.esm":
            continue
        target = out / source.relative_to(base)
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists():
            if not os.path.samefile(source, target):
                raise ValueError(f"Staged asset differs from original: {target}")
        else:
            try:
                os.link(source, target)
            except OSError:
                # A user's GOTY installation and the converter may be on
                # different drives, where Windows cannot create a hard link.
                shutil.copy2(source, target)


def stage(manifest: Path, base: Path, out: Path):
    config = json.loads(manifest.read_text(encoding="utf-8"))
    entries = [item for item in config["load_order"] if item.get("enabled", True)]
    omitted_lua = config.get("omitted_openmw_lua", [])
    if (not isinstance(omitted_lua, list) or
            any(not isinstance(name, str) or not name.lower().endswith(".omwscripts")
                for name in omitted_lua)):
        raise ValueError("omitted_openmw_lua must list OpenMW script filenames")
    names = ["Morrowind.esm"]
    paths = []
    used_mod_ids = set()
    asset_overlays = []
    asset_providers = OrderedDict()
    for item in entries:
        path = Path(item["path"])
        if not path.is_absolute():
            path = (manifest.parent / path).resolve()
        if not path.is_file():
            raise FileNotFoundError(path)
        if path.name.casefold() in (name.casefold() for name in names):
            raise ValueError(f"Duplicate plugin name: {path.name}")
        master_names = masters(path)
        missing = [name for name in master_names if name.casefold() not in (n.casefold() for n in names)]
        if missing:
            raise ValueError(f"{path.name} requires earlier master(s): {', '.join(missing)}")
        names.append(path.name)
        mod_id = item.get("id", "") or (plugin_id(path.name) if path.suffix.casefold() == ".esp" else "")
        if mod_id and not re.fullmatch(r"[a-z][a-z0-9_]{0,47}", mod_id):
            raise ValueError(f"Invalid mod id {mod_id!r}; use lowercase letters, digits and underscore")
        if mod_id and mod_id in used_mod_ids:
            raise ValueError(f"Duplicate mod id {mod_id!r}; give the conflicting plugin an explicit id")
        if mod_id:
            used_mod_ids.add(mod_id)
        assets = item.get("assets", [])
        if isinstance(assets, str):
            assets = [assets]
        if not isinstance(assets, list) or any(not isinstance(folder, str) for folder in assets):
            raise ValueError(f"{path.name}: assets must list folders containing Meshes/Textures/etc")
        for folder in assets:
            directory = Path(folder)
            if not directory.is_absolute():
                directory = (manifest.parent / directory).resolve()
            if not directory.is_dir() or ";" in str(directory):
                raise ValueError(f"{path.name}: invalid asset folder: {directory}")
            if directory not in asset_overlays:
                asset_overlays.append(directory)
            providers = asset_providers.setdefault(directory, [])
            if mod_id not in providers:
                providers.append(mod_id)
        paths.append((path, mod_id, master_names))

    original = base / "Data Files" / "Morrowind.esm"
    if not original.is_file() or original.resolve() == (out / "Data Files" / "Morrowind.esm").resolve():
        raise ValueError("Input and output ESM must be separate")
    link_original_assets(base, out)
    cells = {cell_key(rec): rec for rec in read_records(original, {"CELL"})}
    origins = {}
    for key, rec in cells.items():
        _, refs = split_cell(rec)
        origins[key] = {"morrowind.esm": {
            struct.unpack("<I", block[0][1])[0] & 0xFFFFFF: struct.unpack("<I", block[0][1])[0]
            for block in refs}}
    changed_cells = OrderedDict()
    ref_history = ReferenceHistory()
    header_history = CellHeaderHistory()
    overlay_records = []
    ltex_count = sum(1 for _ in read_records(original, {"LTEX"}))
    stats = []
    for path, mod_id, master_names in paths:
        offset = ltex_count
        count = 0
        for rec in read_records(path):
            if rec.tag == "TES3":
                continue
            if rec.tag == "CELL":
                # DELE inside an FRMR block deletes just that reference. Keep
                # it in the merged cell: cell_refs() already filters it out.
                header, _ = split_cell(rec)
                if any(tag == "DELE" for tag, _ in header):
                    raise ValueError(f"{path.name}: deleted CELL record needs explicit support: {rec.id}")
            elif rec.get("DELE") is not None:
                raise ValueError(f"{path.name}: deleted record needs explicit support: {rec.tag} {rec.id}")
            if rec.tag == "LTEX":
                rec = remap_ltex(rec, offset)
                ltex_count += 1
            elif rec.tag == "LAND":
                rec = remap_land(rec, offset)
            elif rec.tag == "CELL":
                rec, moves = extract_cell_moves(rec)
                key = cell_key(rec)
                rec = merge_cell(cells.get(key), rec, path.name, master_names,
                                 origins.setdefault(key, {}), mod_id, ref_history, header_history)
                cells[key] = rec
                changed_cells[key] = rec
                if moves:
                    apply_cell_moves(cells, origins, changed_cells, key, moves,
                                     path.name, master_names, mod_id, ref_history)
                count += 1
                continue
            overlay_records.append(tag_record(rec, mod_id))
            count += 1
        stats.append((path.name, mod_id, count, master_names))

    output = out / "Data Files" / "Morrowind.esm"
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".esm.tmp")
    with original.open("rb") as source, temporary.open("wb") as dest:
        while chunk := source.read(4 * 1024 * 1024):
            dest.write(chunk)
        for rec in overlay_records:
            dest.write(encode_record(rec))
        for rec in changed_cells.values():
            dest.write(encode_record(rec))
    os.replace(temporary, output)
    (out / "load-order.json").write_text(json.dumps({"load_order": names,
        "source_profile": config.get("source_profile", ""),
        "omitted_openmw_lua": omitted_lua,
        "plugins": [{"name": name, "id": mod_id, "records": count, "masters": master_names}
                    for name, mod_id, count, master_names in stats]}, indent=2), encoding="utf-8")
    (out / "asset-overlays.json").write_text(json.dumps([str(path) for path in asset_overlays], indent=2), encoding="utf-8")
    (out / "asset-layers.json").write_text(json.dumps([
        {"path": str(path), "sources": providers} for path, providers in asset_providers.items()
    ], indent=2), encoding="utf-8")
    (out / "cell-reference-variants.json").write_text(
        json.dumps({"reference_variants": ref_history.export()}, separators=(",", ":")), encoding="utf-8")
    (out / "cell-header-variants.json").write_text(
        json.dumps({"header_variants": header_history.export()}, separators=(",", ":")), encoding="utf-8")
    print(f"Staged {len(paths)} plugins into {output} ({output.stat().st_size:,} bytes)")
    print(f"  reference histories: {len(ref_history.export())}")
    print(f"  CELL header histories: {len(header_history.export())}")
    for name, _, count, _ in stats:
        print(f"  {name}: {count} records")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--base", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    stage(args.manifest.resolve(), args.base.resolve(), args.out.resolve())


if __name__ == "__main__":
    main()
