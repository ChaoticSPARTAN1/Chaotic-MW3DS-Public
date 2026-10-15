"""Package placeable NIF alternatives for source-owned files at the same path."""

import hashlib

from mwfiles import asset_name
from object_geometry import reference_identity


def mesh_chains(db, arch, references, overrides=None, extra_ids=()):
    ids = {ref["id"].lower() for ref in references if ref.get("id")}
    ids.update(key.lower() for key in extra_ids)
    paths = set()
    for key in ids:
        record = (overrides or {}).get(key, db["objects"].get(key))
        if record is None or record.tag in ("NPC_", "CREA", "LEVC"):
            continue
        model = record.zstr("MODL")
        if model:
            paths.add(asset_name("meshes\\" + model))
    chains = []
    for path in sorted(paths):
        versions = arch.versions(path)
        # Earlier bytes below the last always-present layer are unreachable.
        start = next((i for i in range(len(versions) - 1, -1, -1)
                      if "" in versions[i].sources), 0)
        versions = versions[start:]
        if not versions or not any("" not in version.sources for version in versions):
            continue
        hashes = {hashlib.sha256(version.read()).digest() for version in versions}
        if "" not in versions[0].sources:
            hashes.add(None)  # an additive mesh can disappear
        if len(hashes) > 1:
            chains.append((path, versions))
    return chains


def build_mesh_geometry(chains, base, baseline, convert):
    """convert(choices, filename) rebuilds one object/LAND/header cell choice."""
    if not chains:
        return None
    sources = sorted({source for _, chain in chains for version in chain
                      for source in version.sources if source})
    if len(sources) > 10:
        raise ValueError("Too many placeable mesh asset sources for one cell")
    choices = {}
    for mask in range(1 << len(sources)):
        disabled = {source for bit, source in enumerate(sources) if mask & (1 << bit)}
        versions = tuple(next((i for i in range(len(chain) - 1, -1, -1)
                               if chain[i].active(disabled)), -1) for _, chain in chains)
        choices[versions] = None
    profiles = []
    for index, versions in enumerate(choices):
        latest = all(version == len(chain) - 1 for version, (_, chain) in zip(versions, chains))
        filename = base if latest else f"{base}_mesh_p{index}"
        if not latest:
            selected = {path: chain[version] if version >= 0 else None
                        for (path, chain), version in zip(chains, versions)}
            alternate = convert(selected, filename)
            if reference_identity(alternate["refs"]) != reference_identity(baseline["refs"]):
                raise ValueError(f"Mesh source choice changed reference identity in {base}")
            if [record.id.lower() for record in alternate["npcs"]] != [
                    record.id.lower() for record in baseline["npcs"]]:
                raise ValueError(f"Mesh source choice changed actor order in {base}")
        profiles.append({"versions": versions, "file": filename})
    return {"base": base,
            "assets": [{"id": path, "versions": [{"sources": version.sources} for version in chain]}
                       for path, chain in chains], "profiles": profiles}
