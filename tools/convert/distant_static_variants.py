"""Pack distant landmarks from joint record, binary mesh and texture choices."""

import base64
from collections import ChainMap, defaultdict
from contextlib import nullcontext
import hashlib
import struct

from distant import STATIC_TYPES, distant_statics, static_record
from actor_media import build_actor_media
from mwfiles import Record, cell_refs

ASSET_SUFFIXES = ('.nif', '.dds', '.tga', '.bmp', '.png', '.jpg', '.jpeg', '.gif', '.pcx')


def read_static_index(path):
    """Read the baseline MWS2 index, retaining only offsets and lengths."""
    entries = {}
    with open(path, "rb") as file:
        header = file.read(12)
        if len(header) != 12 or header[:4] != b"MWS2":
            raise ValueError("Distant static baseline is not MWS2")
        count = struct.unpack_from("<I", header, 4)[0]
        if count > 4096:
            raise ValueError("Distant static baseline has too many cells")
        for _ in range(count):
            raw = file.read(20)
            if len(raw) != 20:
                raise ValueError("Short distant static index")
            gx, gy, offset, length, reserved = struct.unpack("<iiIII", raw)
            if reserved or (gx, gy) in entries:
                raise ValueError("Invalid distant static index")
            entries[(gx, gy)] = (offset, length)
    return entries


def parse_reference_version(version):
    location = tuple(version["cell"]) if isinstance(version["cell"], list) else version["cell"]
    subs = [(tag, base64.b64decode(data)) for tag, data in version["subs"]]
    refnum = struct.unpack("<I", next(data for tag, data in subs if tag == "FRMR"))[0]
    refs = cell_refs(Record("CELL", 0, subs))
    if version["deleted"]:
        if refs:
            raise ValueError("Deleted distant reference still has a placement")
        ref = None
    else:
        if len(refs) != 1:
            raise ValueError("Distant reference history has no placement")
        ref = refs[0]
    return {"source": version["source"], "cell": location, "refnum": refnum, "ref": ref}


def select_version(versions, disabled):
    return next((i for i in range(len(versions) - 1, -1, -1)
                 if not versions[i]["source"] or versions[i]["source"] not in disabled), -1)


def selected_cell_refs(xy, baseline, rows, choices):
    """Place each reference history's selected version in its selected cell."""
    refs = list(baseline)
    for row, choice in zip(rows, choices):
        latest = row["versions"][-1]
        selected = row["versions"][choice] if choice >= 0 else None
        replacement = selected["ref"] if selected and selected["cell"] == xy else None
        if latest["cell"] == xy and latest["ref"] is not None:
            at = next((i for i, ref in enumerate(refs)
                       if ref is not None and ref["refnum"] == latest["refnum"]), None)
            if at is None:
                raise ValueError(f"Current distant reference missing in {xy}: {row['id']}")
            refs[at] = replacement
        elif replacement is not None:
            refs.append(replacement)
    return [ref for ref in refs if ref is not None]


class StaticVersion:
    def __init__(self, source, value, index):
        self.sources, self.value, self.index = [source], value, index

    def active(self, disabled):
        return any(not source or source not in disabled for source in self.sources)

    def read(self):
        if isinstance(self.value, Record):
            # Distant object assembly uses its type and model, not its display
            # name, script or inventory metadata.
            value = (self.value.tag, self.value.flags, self.value.zstr('MODL'))
        else:
            value = {key: value for key, value in self.value.items() if key != 'source'}
        return repr(value).encode()


class StaticInputs:
    def __init__(self, arch, rows, object_ids, object_chains):
        self.arch, self.records = arch, {}
        self.references = [f'records/0_references/{index:04}.record' for index in range(len(rows))]
        self.objects = [f'records/1_objects/{key}.record' for key in object_ids]
        for path, row in zip(self.references, rows):
            self.records[path] = [StaticVersion(version['source'], version, index)
                                  for index, version in enumerate(row['versions'])]
        for path, key in zip(self.objects, object_ids):
            self.records[path] = [StaticVersion(source, record, index)
                                  for index, (source, record) in enumerate(object_chains[key])]

    def versions(self, path):
        if path in self.records:
            return self.records[path]
        return self.arch.versions(path) if self.arch is not None else []


def build_static_variants(db, arch, sun_dir, sun, ambient, reference_rows, out):
    """Return split game.json rows; write only meshes that differ from MWS2."""
    objects = db["objects"]
    object_chains = db.get("object_variants", {})
    static_ids = {key for key, rec in objects.items() if rec.tag in STATIC_TYPES}
    static_ids.update(key for key, chain in object_chains.items()
                      if any(rec.tag in STATIC_TYPES for _, rec in chain))
    refs_by_cell = defaultdict(list)
    for row in reference_rows:
        versions = [parse_reference_version(version) for version in row["versions"]]
        if not any(version["ref"] and version["ref"]["id"].lower() in static_ids for version in versions):
            continue
        parsed = {"id": row["id"], "versions": versions}
        for xy in {version["cell"] for version in versions if isinstance(version["cell"], tuple)}:
            refs_by_cell[xy].append(parsed)
    baseline_refs = {}
    object_ids_by_cell = defaultdict(set)
    for xy, cell in db["CELL"].items():
        if not isinstance(xy, tuple):
            continue
        refs = list(cell_refs(cell))
        if (xy in refs_by_cell or any(ref["id"].lower() in static_ids for ref in refs)):
            baseline_refs[xy] = refs
            object_ids_by_cell[xy].update(ref["id"].lower() for ref in refs
                                          if ref["id"].lower() in static_ids and ref["id"].lower() in object_chains)
    for xy, rows in refs_by_cell.items():
        for row in rows:
            object_ids_by_cell[xy].update(version["ref"]["id"].lower() for version in row["versions"]
                                          if version["ref"] and version["ref"]["id"].lower() in object_chains)
    index = read_static_index(out / "distant_statics.bin")
    for old in out.glob("distant_static_v_*.bin"):
        old.unlink()
    model_cache, colour_cache = {}, {}
    owned_assets = bool(arch is not None and any(path.endswith(ASSET_SUFFIXES) for path in arch.owned_names()))
    result = []
    with open(out / "distant_statics.bin", "rb") as baseline_file:
        for xy in sorted(baseline_refs):
            rows = sorted(refs_by_cell.get(xy, []), key=lambda row: row["id"])
            object_ids = sorted(object_ids_by_cell.get(xy, []))
            if not rows and not object_ids and not owned_assets:
                continue
            base = b""
            if xy in index:
                offset, length = index[xy]
                baseline_file.seek(offset)
                base = baseline_file.read(length)
                if len(base) != length:
                    raise ValueError(f"Short distant static baseline for {xy}")
            inputs = StaticInputs(arch, rows, object_ids, object_chains)
            if not owned_assets and not any(chain[0].sources != [''] or len({version.read() for version in chain}) > 1
                                            for chain in inputs.records.values()):
                continue
            encoded = {}

            def convert(choices, key):
                selected = {path: choices.get(path, chain[-1]) for path, chain in inputs.records.items()}
                ref_choices = [selected[path].index if selected[path] is not None else -1 for path in inputs.references]
                refs = selected_cell_refs(xy, baseline_refs[xy], rows, ref_choices)
                overrides = {object_id: selected[path].value if selected[path] is not None else None
                             for object_id, path in zip(object_ids, inputs.objects)}
                binary = {path: choice for path, choice in choices.items() if path not in inputs.records}
                view = arch.with_versions(binary) if binary else arch
                with (view.capture_dependencies() if view is not None else nullcontext({})) as dependencies:
                    mesh = distant_statics(db, view, sun_dir, sun, ambient, only_cells={xy},
                                           refs_by_cell={xy: refs}, objects=ChainMap(overrides, objects),
                                           model_cache=model_cache, colour_cache=colour_cache).get(xy)
                record = static_record(xy, mesh)
                if not choices and record != base:
                    raise ValueError(f'Distant static baseline changed while collecting inputs at {xy}')
                if record == base:
                    filename = None
                elif not record:
                    filename = ""
                else:
                    digest = hashlib.sha256(record).hexdigest()[:12]
                    filename = encoded.get(digest)
                    if filename is None:
                        safe = f"{xy[0]}_{xy[1]}".replace("-", "m")
                        filename = f"distant_static_v_{safe}_{digest}.bin"
                        (out / filename).write_bytes(record)
                        encoded[digest] = filename
                dependencies.update({path: '' for path in inputs.records})
                return {'file': filename}, dependencies

            row = build_actor_media(inputs, f'{xy[0]},{xy[1]}', 0, convert,
                                    suffixes=('.record', *ASSET_SUFFIXES),
                                    max_assets=1024)
            if row and any(profile['file'] is not None for profile in row['profiles']):
                row.pop('version')
                result.append(row)
    return result
