"""Build source-selected near-field cell geometry for overridden object models."""


def geometry_key(record):
    if record is None:
        return None
    model = (record.zstr("MODL") or "").replace("/", "\\").casefold()
    # A light record can alter both its model and the lighting baked onto
    # neighbouring meshes; the whole cell needs the selected light record.
    return record.tag, model, record.get("LHDT") if record.tag == "LIGH" else None


def model_chains(db, references, extra_ids=()):
    """Object histories whose selected record can change this cell's geometry."""
    ids = {ref["id"].lower() for ref in references if ref.get("id")}
    ids.update(key.lower() for key in extra_ids)
    result = []
    for key in sorted(ids):
        chain = db.get("object_variants", {}).get(key)
        if not chain:
            continue
        keys = {geometry_key(record) for _, record in chain}
        # An additive object has an absent state even with only one record.
        # Its placements need a cell mesh without that object's geometry.
        if chain[0][0]:
            keys.add(None)
        if len(keys) < 2:
            continue
        if any(record.tag in ("NPC_", "CREA") for _, record in chain):
            if not all(record.tag in ("NPC_", "CREA") for _, record in chain):
                raise ValueError(f"Object {key} changes between actor and placeable types")
            continue  # actor mesh libraries already select their record version
        result.append((key, chain))
    return result


def reference_identity(refs):
    """Fields that must stay at the same indices across geometry versions."""
    return [(ref.get("id"), ref.get("pos"), ref.get("rot"), ref.get("scale"),
             ref.get("variant"), ref.get("version")) for ref in refs]


def build_object_geometry(chains, bases, convert):
    """Return metadata and use convert(base, overrides, filename) for each mesh choice.

    bases maps each already-built LAND/header geometry filename to its cell
    conversion result. The ref table may change ranges, collision and bounds,
    but reference identity and order must stay stable for saves.
    """
    if not chains:
        return None
    sources = sorted({source for _, chain in chains for source, _ in chain if source})
    if len(sources) > 10 or len(bases) * (1 << len(sources)) > 1024:
        raise ValueError("Too many near-field object geometry combinations for one cell")
    choices = {}
    for mask in range(1 << len(sources)):
        disabled = {source for bit, source in enumerate(sources) if mask & (1 << bit)}
        versions = tuple(next((i for i in range(len(chain) - 1, -1, -1)
                               if not chain[i][0] or chain[i][0] not in disabled), -1)
                         for _, chain in chains)
        choices[versions] = None
    profiles = []
    for base, baseline in bases.items():
        for index, versions in enumerate(choices):
            latest = all(version == len(chain) - 1 for version, (_, chain) in zip(versions, chains))
            filename = base if latest else f"{base}_obj_p{index}"
            if not latest:
                overrides = {key: chain[version][1] if version >= 0 else None
                             for (key, chain), version in zip(chains, versions)}
                alternate = convert(base, overrides, filename)
                if reference_identity(alternate["refs"]) != reference_identity(baseline["refs"]):
                    raise ValueError(f"Object model choice changed reference identity in {base}")
                if [record.id.lower() for record in alternate["npcs"]] != [
                        record.id.lower() for record in baseline["npcs"]]:
                    raise ValueError(f"Object model choice changed actor order in {base}")
            profiles.append({"base": base, "versions": versions, "file": filename})
    return {"objects": [{"id": key, "sources": [source for source, _ in chain]}
                        for key, chain in chains], "profiles": profiles}
