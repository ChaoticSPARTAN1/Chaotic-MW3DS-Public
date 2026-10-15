"""Readers for Morrowind's BSA archives and ESM/ESP record files."""
import os
import copy
import hashlib
import json
import re
import struct
from dataclasses import dataclass
from contextlib import contextmanager
from pathlib import Path

from envfile import require
from creature_sounds import add_generator

MORROWIND_DIR = Path(require("MW3DS_MORROWIND_DIR", "the folder of your Morrowind install (with Morrowind.ini and Data Files)"))
DATA_FILES = MORROWIND_DIR / "Data Files"
OVERLAYS = [Path(p) for p in os.environ.get("MW3DS_OVERLAY_DIRS", "").split(";") if p.strip()]


class BSA:
    """Morrowind (TES3) BSA archive: flat file table, lowercase backslash paths."""

    def __init__(self, path):
        self.path = Path(path)
        with open(self.path, "rb") as f:
            version, hash_offset, count = struct.unpack("<3I", f.read(12))
            if version != 0x100:
                raise ValueError(f"{path}: not a TES3 BSA (version {version:#x})")
            sizes_offsets = struct.unpack(f"<{count * 2}I", f.read(count * 8))
            name_offsets = struct.unpack(f"<{count}I", f.read(count * 4))
            names_start = f.tell()
            names = f.read(12 + hash_offset - names_start)
        data_start = 12 + hash_offset + count * 8
        self.files = {}
        for i in range(count):
            end = names.index(b"\0", name_offsets[i])
            name = names[name_offsets[i]:end].decode("latin-1").lower()
            self.files[name] = (data_start + sizes_offsets[i * 2 + 1], sizes_offsets[i * 2])

    def read(self, name):
        offset, size = self.files[name.lower().replace("/", "\\")]
        with open(self.path, "rb") as f:
            f.seek(offset)
            return f.read(size)


def asset_name(name):
    """TES3 virtual path, independent of the converter host's path separator."""
    normalized = name.replace("/", "\\").lower()
    parts = [part for part in normalized.split("\\") if part and part != "."]
    if (not parts or normalized.startswith("\\") or
            any(part == ".." or ":" in part for part in parts)):
        raise ValueError(f"Invalid asset path: {name!r}")
    return "\\".join(parts)


@dataclass(frozen=True)
class AssetVersion:
    name: str
    sources: tuple
    origin: Path
    archive: BSA | None = None

    def read(self):
        return self.archive.read(self.name) if self.archive else self.origin.read_bytes()

    def active(self, disabled_sources):
        # Shared assets remain available while at least one provider is on.
        return any(not source or source not in disabled_sources for source in self.sources)


class Archives:
    """Retain asset layers and read the last available source version.

    Untagged legacy overlay folders stay always enabled. Staged asset-layers.json
    gives explicitly owned folders their ESP providers; ownership is not guessed
    from an asset filename or from a combined installed-mods folder.
    """

    def __init__(self, bsa_names=("Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"),
                 *, data_files=None, overlays=None, disabled_sources=()):
        self.data_files = Path(data_files) if data_files is not None else DATA_FILES
        self.disabled_sources = frozenset(disabled_sources)
        declared = []
        manifest = self.data_files.parent / "asset-layers.json"
        if manifest.is_file():
            declared = json.loads(manifest.read_text(encoding="utf-8"))
            if not isinstance(declared, list):
                raise ValueError("asset-layers.json must contain a list")
        ownership = {}
        for row in declared:
            if not isinstance(row, dict) or not isinstance(row.get("path"), str):
                raise ValueError("Asset layer requires a path")
            sources = row.get("sources")
            if (not isinstance(sources, list) or not sources or
                    any(not isinstance(s, str) or (s and not re.fullmatch(r"[a-z][a-z0-9_]{0,47}", s))
                        for s in sources)):
                raise ValueError("Asset layer requires valid source IDs")
            directory = Path(row["path"])
            if not directory.is_absolute():
                directory = manifest.parent / directory
            key = directory.resolve()
            if key in ownership:
                raise ValueError(f"Duplicate asset layer: {directory}")
            ownership[key] = tuple(dict.fromkeys(sources))
        if overlays is None:
            overlays = OVERLAYS or list(ownership)
        self.layers = [(self.data_files, ("",))]
        seen = set()
        for directory in overlays:
            directory = Path(directory).resolve()
            if directory in seen:
                continue
            if not directory.is_dir():
                raise FileNotFoundError(directory)
            seen.add(directory)
            self.layers.append((directory, ownership.get(directory, ("",))))
        self._archives = [(BSA(self.data_files / n), ("",)) for n in bsa_names
                          if (self.data_files / n).is_file()]
        for directory, sources in self.layers[1:]:
            self._archives.extend((BSA(path), sources) for path in sorted(directory.iterdir())
                                  if path.is_file() and path.suffix.casefold() == ".bsa")
        self.bsas = [archive for archive, _ in self._archives]
        self._loose_indexes = {}
        self._names = None
        self._dependency_scopes = []
        self._version_choices = {}

    def with_disabled(self, source_ids):
        """Reuse file indexes while choosing another enabled set."""
        selected = copy.copy(self)
        selected.disabled_sources = frozenset(source_ids)
        selected._names = None
        selected._dependency_scopes = []
        return selected

    def owned_names(self, suffix=''):
        """Candidate files with explicit ESP providers; ownership stays explicit."""
        names = set()
        for directory, sources in self.layers:
            if '' not in sources:
                names.update(name for name in self._loose_index(directory) if name.endswith(suffix))
        for archive, sources in self._archives:
            if '' not in sources:
                names.update(name for name in archive.files if name.endswith(suffix))
        return names

    def with_versions(self, choices):
        """A conversion view with explicit per-path choices, including absence."""
        selected = self.with_disabled(self.disabled_sources)
        selected._version_choices = dict(self._version_choices)
        for name, version in choices.items():
            name = asset_name(name)
            if version is not None and (version.name != name or version not in self.versions(name)):
                raise ValueError(f"Asset version does not belong to {name}")
            selected._version_choices[name] = version
        return selected

    def _loose_index(self, directory):
        if directory not in self._loose_indexes:
            self._loose_indexes[directory] = {
                asset_name(str(path.relative_to(directory))): path
                for path in directory.rglob("*") if path.is_file()}
        return self._loose_indexes[directory]

    def _loose_file(self, directory, name):
        candidate = directory.joinpath(*name.split("\\"))
        if candidate.is_file():
            return candidate
        # Windows resolves case itself; POSIX needs the original spelling.
        if os.name != "nt":
            indexed = self._loose_index(directory).get(name)
            if indexed is not None and indexed.is_file():
                return indexed
        return None

    def versions(self, name):
        """All archive and loose-file versions, lowest priority first."""
        name = asset_name(name)
        result = [AssetVersion(name, sources, archive.path, archive)
                  for archive, sources in self._archives if name in archive.files]
        # Preserve existing precedence: loose game data overrides BSAs,
        # then ordered loose mod folders override loose game data.
        for directory, sources in self.layers:
            path = self._loose_file(directory, name)
            if path is not None:
                result.append(AssetVersion(name, sources, path))
        return result

    def selected(self, name):
        name = asset_name(name)
        if name in self._version_choices:
            version = self._version_choices[name]
            if version is None:
                raise FileNotFoundError(name)
            return version
        for version in reversed(self.versions(name)):
            if version.active(self.disabled_sources):
                return version
        raise FileNotFoundError(name)

    def exists(self, name):
        try:
            self.selected(name)
            present = True
        except (FileNotFoundError, ValueError):
            present = False
        if self._dependency_scopes:
            try:
                key = asset_name(name)
            except ValueError:
                return present
            self._record_dependency(key, {"exists": present})
        return present

    def read(self, name):
        try:
            version = self.selected(name)
            data = version.read()
        except FileNotFoundError:
            self._record_dependency(asset_name(name), {"exists": False})
            raise
        if self._dependency_scopes:
            self._record_dependency(version.name, {"exists": True, "sha256": hashlib.sha256(data).hexdigest()})
        return data

    def _record_dependency(self, name, entry):
        for scope in self._dependency_scopes:
            previous = scope.get(name, {})
            scope[name] = {**previous, **entry} if entry["exists"] else entry

    @contextmanager
    def capture_dependencies(self):
        """Record content reads and presence queries, including nested consumers."""
        dependencies = {}
        self._dependency_scopes.append(dependencies)
        try:
            yield dependencies
        finally:
            self._dependency_scopes.pop()

    def dependencies_current(self, dependencies):
        if not isinstance(dependencies, dict):
            return False  # older caches have no evidence about source assets
        for name, previous in dependencies.items():
            if not isinstance(previous, dict) or not isinstance(previous.get("exists"), bool):
                return False
            if self.exists(name) != previous["exists"]:
                return False
            if "sha256" in previous:
                try:
                    if self.fingerprint(name) != previous["sha256"]:
                        return False
                except FileNotFoundError:
                    return False
        return True

    def fingerprint(self, name):
        return hashlib.sha256(self.read(name)).hexdigest()

    def names(self):
        if self._names is not None:
            return self._names
        candidates = set()
        for archive, sources in self._archives:
            if any(not source or source not in self.disabled_sources for source in sources):
                candidates.update(archive.files)
        for directory, sources in self.layers:
            if any(not source or source not in self.disabled_sources for source in sources):
                candidates.update(self._loose_index(directory))
        self._names = candidates
        for name, version in self._version_choices.items():
            if version is None:
                candidates.discard(name)
            else:
                candidates.add(name)
        return candidates


class Record:
    __slots__ = ("tag", "flags", "subs")

    def __init__(self, tag, flags, subs):
        self.tag, self.flags, self.subs = tag, flags, subs

    def get(self, tag):
        for t, d in self.subs:
            if t == tag:
                return d
        return None

    def zstr(self, tag):
        d = self.get(tag)
        return None if d is None else d.split(b"\0", 1)[0].decode("latin-1")

    @property
    def id(self):
        return self.zstr("NAME")


def read_records(path, wanted=None):
    """Yields Records from an ESM/ESP. `wanted` limits parsing to those record tags."""
    with open(path, "rb") as f:
        data = f.read()
    pos, end = 0, len(data)
    while pos < end:
        tag = data[pos:pos + 4].decode("latin-1")
        size, _, flags = struct.unpack_from("<3I", data, pos + 4)
        body_start = pos + 16
        pos = body_start + size
        if wanted and tag not in wanted:
            continue
        subs, p = [], body_start
        while p < pos:
            stag = data[p:p + 4].decode("latin-1")
            (ssize,) = struct.unpack_from("<I", data, p + 4)
            subs.append((stag, data[p + 8:p + 8 + ssize]))
            p += 8 + ssize
        yield Record(tag, flags, subs)


# Record types with a MODL we can place in a cell as a static mesh (first pass: no NPCs)
MODEL_TYPES = {"STAT", "DOOR", "ACTI", "CONT", "LIGH", "MISC", "WEAP", "ARMO", "CLOT",
               "BOOK", "ALCH", "APPA", "INGR", "LOCK", "PROB", "REPA", "CREA", "BODY"}


def cell_refs(cell):
    """Splits a CELL record's subrecords into placed references."""
    refs, cur = [], None
    for tag, d in cell.subs:
        if tag == "FRMR":
            cur = {"id": None, "refnum": struct.unpack("<I", d)[0],
                   "scale": 1.0, "pos": None, "rot": None, "deleted": False}
            refs.append(cur)
        elif cur is None:
            continue
        elif tag == "NAME":
            cur["id"] = d.split(b"\0", 1)[0].decode("latin-1")
        elif tag == "XSCL":
            cur["scale"] = struct.unpack("<f", d)[0]
        elif tag == "DATA":
            v = struct.unpack("<6f", d)
            cur["pos"], cur["rot"] = v[:3], v[3:]
        elif tag == "DELE":
            cur["deleted"] = True
        elif tag == "DODT":
            cur["dest"] = struct.unpack("<6f", d)
        elif tag == "DNAM":
            cur["dest_cell"] = d.split(b"\0", 1)[0].decode("latin-1")
        elif tag == "FLTV":
            cur["lock"] = struct.unpack("<i", d)[0]
        elif tag == "KNAM":
            cur["key"] = d.split(b"\0", 1)[0].decode("latin-1")
        elif tag == "NAM9":
            cur["count"] = struct.unpack("<i", d)[0]
        elif tag == "XSOL":
            cur["soul"] = d.split(b"\0", 1)[0].decode("latin-1").lower()     # a filled soul gem lying about
        elif tag == "XCHG":
            cur["charge"] = struct.unpack("<f", d)[0]                           # an enchanted item's charge
        elif tag in ("ANAM", "BNAM", "CNAM", "TNAM"):
            key = {"ANAM": "owner", "BNAM": "oglob", "CNAM": "ofac", "TNAM": "trap"}[tag]
            cur[key] = d.split(b"\0", 1)[0].decode("latin-1").lower()
        elif tag == "INDX":
            cur["orank"] = struct.unpack("<i", d)[0]
        elif tag == "MWMD":
            cur["mod"] = d.split(b"\0", 1)[0].decode("ascii")
    return [r for r in refs if r["pos"] and not r["deleted"]]


def order_dialogue_infos(infos):
    """Respect TES3 INFO PNAM/NNAM links after later plugins replace or insert responses.

    Record order alone puts every expansion response after its Morrowind parent,
    which lets broad base dialogue take priority over DLC quest responses.
    Keep source order for independent or malformed link chains.
    """
    import heapq

    by_id = {r.zstr("INAM"): i for i, r in enumerate(infos)}
    edges = [set() for _ in infos]
    incoming = [0] * len(infos)

    def link(before, after):
        if before is None or after is None or before == after or after in edges[before]:
            return
        edges[before].add(after)
        incoming[after] += 1

    for i, r in enumerate(infos):
        link(by_id.get(r.zstr("PNAM")), i)
        link(i, by_id.get(r.zstr("NNAM")))
    ready = [i for i, count in enumerate(incoming) if count == 0]
    heapq.heapify(ready)
    ordered = []
    seen = set()
    while len(ordered) < len(infos):
        if not ready:
            # A broken plugin can leave a cycle. Retain the earliest remaining
            # record, then continue honoring every other usable link.
            ready.append(next(i for i in range(len(infos)) if i not in seen))
        i = heapq.heappop(ready)
        if i in seen:
            continue
        seen.add(i)
        ordered.append(infos[i])
        for j in edges[i]:
            incoming[j] -= 1
            if incoming[j] == 0:
                heapq.heappush(ready, j)
    return ordered


def load_db(path=None):
    """One pass over Morrowind.esm collecting everything the level tools use."""
    db = {"objects": {}, "object_variants": {}, "ENCH": {}, "enchantment_variants": {}, "SCPT": {}, "script_variants": {}, "SSCR": [], "sscr_sources": {}, "GLOB": {}, "global_variants": {},
          "GMST": {}, "gmst_variants": {}, "CLAS": {}, "class_variants": {}, "RACE": {}, "race_variants": {},
          "BSGN": {}, "birthsign_variants": {}, "faction_variants": {},
          "SPEL": {}, "spell_variants": {}, "SOUN": {}, "sound_variants": {}, "SKIL": {}, "skill_variants": {}, "CELL": {}, "FACT": {}, "LAND": {}, "land_variants": {}, "LTEX": {}, "ltex_variants": {}, "REGN": {},
          "region_records": {}, "region_variants": {},
          "LEVC": {}, "leveled_creature_variants": {}, "LEVI": {}, "leveled_item_variants": {}, "MGEF": {}, "magic_effect_variants": {}, "PGRD": {}, "pgrd_variants": {}, "SNDG": {}, "dialogue": [], "dialogue_variants": {}}
    dial = None
    dialogue_by_name = {}
    latest_leveled_item = {}
    latest_leveled_creature = {}
    latest_magic_effect = {}
    skip = {"TES3"}
    for r in read_records(path or DATA_FILES / "Morrowind.esm"):
        t = r.tag
        if t in skip:
            continue
        if t == "SNDG":
            add_generator(db["SNDG"], r)
            continue
        if t == "DIAL":
            key = (r.id.casefold(), r.get("DATA")[0])
            dial = dialogue_by_name.get(key)
            if dial is None:
                dial = {"name": r.id, "type": key[1], "infos": [], "_info_index": {}}
                dialogue_by_name[key] = dial
                db["dialogue"].append(dial)
        elif t == "INFO":
            if dial is not None:
                info_id = r.zstr("INAM")
                index = dial["_info_index"].get(info_id)
                source = r.zstr("MWMD") or ""
                version_key = (dial["name"].casefold(), dial["type"], (info_id or "").casefold())
                variants = db["dialogue_variants"].get(version_key)
                if index is None:
                    dial["_info_index"][info_id] = len(dial["infos"])
                    dial["infos"].append(r)
                    if source:
                        db["dialogue_variants"][version_key] = [(source, r)]
                else:
                    if variants is not None:
                        variants.append((source, r))
                    elif source or dial["infos"][index].zstr("MWMD"):
                        previous = dial["infos"][index]
                        db["dialogue_variants"][version_key] = [
                            (previous.zstr("MWMD") or "", previous), (source, r)]
                    dial["infos"][index] = r
        elif t == "SCPT":
            name = r.get("SCHD")[:32].split(b"\0", 1)[0].decode("latin-1").lower()
            source = r.zstr("MWMD") or ""
            script = r.zstr("SCTX") or ""
            chain = db["script_variants"].get(name)
            if chain is not None:
                chain.append((source, script))
            elif name in db["SCPT"] and source:
                db["script_variants"][name] = [("", db["SCPT"][name]), (source, script)]
            elif source:
                db["script_variants"][name] = [(source, script)]
            db["SCPT"][name] = script
        elif t == "SSCR":
            if r.id:
                key = r.id.casefold()
                if key not in db["sscr_sources"]:
                    db["SSCR"].append(r.id)
                    db["sscr_sources"][key] = []
                source = r.zstr("MWMD") or ""
                if source not in db["sscr_sources"][key]:
                    db["sscr_sources"][key].append(source)
        elif t == "GLOB":
            v = r.get("FLTV")
            key = r.id.lower()
            source = r.zstr("MWMD") or ""
            value = (r.zstr("FNAM"), struct.unpack("<f", v)[0] if v else 0.0)
            chain = db["global_variants"].get(key)
            if chain is not None:
                chain.append((source, value))
            elif key in db["GLOB"] and source:
                db["global_variants"][key] = [("", db["GLOB"][key]), (source, value)]
            elif source:
                db["global_variants"][key] = [(source, value)]
            db["GLOB"][key] = value
        elif t == "GMST":
            if r.get("STRV") is not None:
                val = r.get("STRV").split(b"\0", 1)[0].decode("latin-1")
            elif r.get("INTV") is not None:
                val = struct.unpack("<i", r.get("INTV"))[0]
            elif r.get("FLTV") is not None:
                val = struct.unpack("<f", r.get("FLTV"))[0]
            else:
                val = ""
            key = r.id.lower()
            source = r.zstr("MWMD") or ""
            chain = db["gmst_variants"].get(key)
            if chain is not None:
                chain.append((source, val))
            elif key in db["GMST"] and source:
                db["gmst_variants"][key] = [("", db["GMST"][key]), (source, val)]
            elif source:
                db["gmst_variants"][key] = [(source, val)]
            db["GMST"][key] = val
        elif t == "SKIL":
            key = struct.unpack("<i", r.get("INDX"))[0]
            source = r.zstr("MWMD") or ""
            chain = db["skill_variants"].get(key)
            if chain is not None:
                chain.append((source, r))
            elif key in db["SKIL"] and source:
                db["skill_variants"][key] = [("", db["SKIL"][key]), (source, r)]
            elif source:
                db["skill_variants"][key] = [(source, r)]
            db["SKIL"][key] = r
        elif t == "CELL":
            if struct.unpack("<I", r.get("DATA")[:4])[0] & 1:
                db["CELL"][r.id] = r
            else:
                db["CELL"][struct.unpack("<ii", r.get("DATA")[4:12])] = r
        elif t == "PGRD":
            # Path grid: points (x, y, z; exterior ones relative to the cell's corner) and edges
            gx, gy = struct.unpack_from("<ii", r.get("DATA"))
            pts = r.get("PGRP") or b""
            points = [struct.unpack_from("<3iBBH", pts, i * 16) for i in range(len(pts) // 16)]
            conns = r.get("PGRC") or b""
            targets = struct.unpack(f"<{len(conns) // 4}I", conns)
            edges, k = [], 0
            for i, p in enumerate(points):
                for t2 in targets[k:k + p[4]]:
                    if t2 < len(points) and i < t2:
                        edges.append((i, t2))
                k += p[4]
            name = r.zstr("NAME") or ""
            key = (gx, gy) if (gx or gy or not name) else name
            if key in db["PGRD"] and key == (0, 0) and name:
                key = name
            entry = ([p[:3] for p in points], edges)
            source = r.zstr("MWMD") or ""
            chain = db["pgrd_variants"].get(key)
            if chain is not None:
                chain.append((source, entry))
            elif key in db["PGRD"] and source:
                db["pgrd_variants"][key] = [("", db["PGRD"][key]), (source, entry)]
            elif source:
                db["pgrd_variants"][key] = [(source, entry)]
            db["PGRD"][key] = entry
        elif t == "MGEF":
            # magic effect: school (0 alteration .. 5 restoration), base cost
            school, cost = struct.unpack_from("<if", r.get("MEDT"))
            key = struct.unpack("<i", r.get("INDX"))[0]
            source = r.zstr("MWMD") or ""
            chain = db["magic_effect_variants"].get(key)
            if chain is not None:
                chain.append((source, r))
            elif key in latest_magic_effect and source:
                db["magic_effect_variants"][key] = [("", latest_magic_effect[key]), (source, r)]
            elif source:
                db["magic_effect_variants"][key] = [(source, r)]
            latest_magic_effect[key] = r
            db["MGEF"][key] = {"school": school, "cost": cost}
        elif t in ("LEVC", "LEVI"):
            # (level, creature / item or nested list id) pairs: CNAM / INAM then INTV
            entries, cur = [], None
            for tag, d in r.subs:
                if tag in ("CNAM", "INAM"):
                    cur = d.split(b"\0", 1)[0].decode("latin-1")
                elif tag == "INTV" and cur is not None:
                    entries.append((struct.unpack("<H", d[:2])[0], cur))
                    cur = None
            key = r.id.lower()
            if t in ("LEVI", "LEVC"):
                source = r.zstr("MWMD") or ""
                variant_name = "leveled_item_variants" if t == "LEVI" else "leveled_creature_variants"
                latest = latest_leveled_item if t == "LEVI" else latest_leveled_creature
                chain = db[variant_name].get(key)
                if chain is not None:
                    chain.append((source, r))
                elif key in latest and source:
                    db[variant_name][key] = [("", latest[key]), (source, r)]
                elif source:
                    db[variant_name][key] = [(source, r)]
                latest[key] = r
            db[t][key] = entries
        elif t == "REGN":
            key = r.id.lower()
            source = r.zstr("MWMD") or ""
            chain = db["region_variants"].get(key)
            if chain is not None:
                chain.append((source, r))
            elif key in db["region_records"] and source:
                db["region_variants"][key] = [("", db["region_records"][key]), (source, r)]
            elif source:
                db["region_variants"][key] = [(source, r)]
            db["region_records"][key] = r
            db["REGN"][key] = r.zstr("FNAM") or r.id
        elif t == "LAND":
            key = struct.unpack("<ii", r.get("INTV"))
            source = r.zstr("MWMD") or ""
            chain = db["land_variants"].get(key)
            if chain is not None:
                chain.append((source, r))
            elif key in db["LAND"] and source:
                db["land_variants"][key] = [("", db["LAND"][key]), (source, r)]
            elif source:
                db["land_variants"][key] = [(source, r)]
            db["LAND"][key] = r
        elif t == "LTEX":
            # VTEX values are LTEX index + 1 (0 = the default land texture)
            key = struct.unpack("<i", r.get("INTV"))[0]
            source, name = r.zstr("MWMD") or "", r.zstr("DATA")
            chain = db["ltex_variants"].get(key)
            if chain is not None:
                chain.append((source, name))
            elif key in db["LTEX"] and source:
                db["ltex_variants"][key] = [("", db["LTEX"][key]), (source, name)]
            elif source:
                db["ltex_variants"][key] = [(source, name)]
            db["LTEX"][key] = name
        elif t in ("CLAS", "RACE", "BSGN", "SPEL", "SOUN", "FACT", "ENCH"):
            key = r.id.lower()
            variant_names = {"CLAS": "class_variants", "RACE": "race_variants",
                             "BSGN": "birthsign_variants", "SPEL": "spell_variants",
                             "FACT": "faction_variants", "SOUN": "sound_variants",
                             "ENCH": "enchantment_variants"}
            if t in variant_names:
                source = r.zstr("MWMD") or ""
                variants = db[variant_names[t]]
                chain = variants.get(key)
                if chain is not None:
                    chain.append((source, r))
                elif key in db[t] and source:
                    variants[key] = [("", db[t][key]), (source, r)]
                elif source:
                    variants[key] = [(source, r)]
            db[t][key] = r
        elif r.id:
            key = r.id.lower()
            source = r.zstr("MWMD") or ""
            chain = db["object_variants"].get(key)
            if chain is not None:
                chain.append((source, r))
            elif key in db["objects"] and source:
                db["object_variants"][key] = [("", db["objects"][key]), (source, r)]
            elif source:
                db["object_variants"][key] = [(source, r)]
            db["objects"][key] = r
    for dial in db["dialogue"]:
        dial["infos"] = order_dialogue_infos(dial["infos"])
        del dial["_info_index"]
    return db


def select_dialogue(db, enabled_ids):
    """Resolve INFO overrides for an enabled ESP set, preserving prior versions.

    This operates on converted-source records before INFO bodies and conditions are
    compiled. The runtime's modular pack must make the same selection on reload.
    """
    selected = []
    variants = db.get("dialogue_variants", {})
    for dial in db["dialogue"]:
        infos = []
        for info in dial["infos"]:
            key = (dial["name"].casefold(), dial["type"], (info.zstr("INAM") or "").casefold())
            chain = variants.get(key)
            if chain is None:
                infos.append(info)
                continue
            chosen = next((record for source, record in reversed(chain)
                           if not source or source in enabled_ids), None)
            if chosen is not None:
                infos.append(chosen)
        if infos:
            selected.append({"name": dial["name"], "type": dial["type"],
                             "infos": order_dialogue_infos(infos)})
    return selected
