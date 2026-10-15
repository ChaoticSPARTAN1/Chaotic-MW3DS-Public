"""Player attachments composed from independently selected BODY, RACE and item records."""
import hashlib
import itertools
import struct

from firstperson import FirstPerson
from npc import item_parts


def signature(record):
    if record.tag == 'BODY':
        return (record.tag, record.get('BYDT'), record.zstr('FNAM'), record.zstr('MODL'))
    if record.tag == 'RACE':
        return (record.tag, struct.unpack_from('<i', record.get('RADT'), 136)[0] & 2)
    return (record.tag, record.zstr('MODL'), tuple(tuple(part) for part in item_parts(record)))


def build_firstperson_bindings(baseline, objects):
    """Build scoped profiles before fp.write; binary profiles are built afterwards.

    Each race/item includes only its record dependencies. A BODY moved to another
    race remains a dependency of both. First-person counterpart records are
    independent dependencies so their absence restores the ordinary body model.
    """
    db = baseline.db
    object_chains = db.get('object_variants', {})
    race_chains = db.get('race_variants', {})
    bodies = {name: chain for name, chain in object_chains.items()
              if any(record.tag == 'BODY' for _, record in chain)}
    all_bodies = {name: [('', record)] for name, record in db['objects'].items() if record.tag == 'BODY'}
    all_bodies.update(bodies)

    def changed(chain):
        return chain and (chain[0][0] != '' or len({signature(record) for _, record in chain}) > 1)

    def namespace(fresh, key, metadata):
        names = {}
        prefix = 'binding_' + hashlib.sha256(key.encode()).hexdigest()[:16] + '_'
        for name, meshes in fresh.pieces.items():
            if not meshes: continue
            alias = prefix + name
            if len(alias) > 180: alias = prefix + hashlib.sha256(name.encode()).hexdigest()[:24]
            names[name] = alias
            baseline.pieces[alias] = meshes
            baseline.recipes[alias] = (*fresh.recipes[name][:2], name)

        def replace(value):
            if isinstance(value, dict): return {key: replace(entry) for key, entry in value.items()}
            if isinstance(value, list): return [replace(entry) for entry in value]
            return names.get(value, value) if isinstance(value, str) else value
        # Head/hair record ids are data ids, not piece names.
        for choices in ('heads', 'hairs'):
            for sex, entries in metadata.get(choices, {}).items():
                metadata[choices][sex] = [[body_id, names[piece]] for body_id, piece in entries]
        return {key: value if key in ('heads', 'hairs') else replace(value) for key, value in metadata.items()}

    def build(kind, name, dependencies):
        chains = sorted((key, chain) for key, chain in dependencies.items() if changed(chain))
        if not chains: return None
        if len(chains) > 1024: raise ValueError(f'Too many player record dependencies for {kind}:{name}')
        sources = sorted({source for _, chain in chains for source, _ in chain if source})
        if len(sources) > 10: raise ValueError(f'Too many player record sources for {kind}:{name}')
        selections = dict.fromkeys(tuple(next((index for index in range(len(chain) - 1, -1, -1)
                                      if not chain[index][0] or chain[index][0] not in disabled), -1)
                                      for _, chain in chains)
                    for bits in itertools.product((False, True), repeat=len(sources))
                    for disabled in ({source for source, off in zip(sources, bits) if off},))
        profiles = []
        for selection in selections:
            view = {**db, 'objects': dict(db['objects']), 'RACE': dict(db.get('RACE', {}))}
            for (key, chain), index in zip(chains, selection):
                table, record_id = key.split(':', 1)
                target = view['RACE'] if table == 'RACE' else view['objects']
                if index < 0: target.pop(record_id, None)
                else: target[record_id] = chain[index][1]
            fresh = FirstPerson(view, baseline.arch, baseline.textures, baseline.out)
            # Binary sources are unchanged here; reuse parsed inputs safely.
            fresh.nifs, fresh.pose = baseline.nifs, baseline.pose
            if kind == 'race':
                record = view['RACE'].get(name)
                metadata = {'first': fresh.race_entry(record), **fresh.race_entry(record, third=True)} if record else {
                    'first': {'m': {}, 'f': {}}, 'races': {'m': {}, 'f': {}},
                    'heads': {'m': [], 'f': []}, 'hairs': {'m': [], 'f': []}}
            else:
                record = view['objects'].get(name)
                metadata = {'first': fresh.item_entry(record), 'third': fresh.third_item_entry(record)} if record else {
                    'first': {}, 'third': {}}
            metadata = namespace(fresh, repr((kind, name, selection)), metadata)
            profiles.append({'versions': selection, **metadata})
        return {'id': name, 'kind': kind,
                'assets': [{'id': key, 'versions': [{'sources': [source]} for source, _ in chain]}
                           for key, chain in chains], 'profiles': profiles}

    rows = []
    for name in sorted(set(db.get('RACE', {})) | set(race_chains)):
        relevant = {body_id for body_id, chain in all_bodies.items()
                    if any(record.tag == 'BODY' and (record.zstr('FNAM') or '').lower() == name
                           and record.get('BYDT')[1] == 0 and record.get('BYDT')[3] == 0 for _, record in chain)
                    and not body_id.endswith('.1st')}
        relevant |= {body_id + '.1st' for body_id in tuple(relevant)}
        deps = {'BODY:' + body_id: bodies[body_id] for body_id in relevant if body_id in bodies}
        if name in race_chains: deps['RACE:' + name] = race_chains[name]
        row = build('race', name, deps)
        if row: rows.append(row)
    for name in sorted(objects):
        chain = object_chains.get(name, [('', db['objects'][name])] if name in db['objects'] else [])
        if not any(record.tag in ('ARMO', 'CLOT') for _, record in chain): continue
        relevant = {body_id.lower() for _, record in chain for _, male, female in item_parts(record)
                    for body_id in (male, female) if body_id}
        relevant |= {body_id + '.1st' for body_id in tuple(relevant)}
        deps = {'BODY:' + body_id: bodies[body_id] for body_id in relevant if body_id in bodies}
        if not any(changed(value) for value in deps.values()): continue
        deps['ITEM:' + name] = chain
        row = build('item', name, deps)
        if row: rows.append(row)
    return rows


def binding_pieces(row, profile):
    first = profile['first']
    if row['kind'] == 'item':
        return ({first.get('model', '')}
                | {piece for pair in first.get('slots', {}).values() for piece in pair}
                | {piece for pair in profile['third'].values() for piece in pair}) - {''}
    return ({piece for slots in first.values() for piece in slots.values()}
            | {piece for slots in profile['races'].values() for piece in slots.values()}
            | {piece for name in ('heads', 'hairs') for entries in profile[name].values() for _, piece in entries}) - {''}
