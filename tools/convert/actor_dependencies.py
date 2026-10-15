"""Joint record and binary input choices for NPC/creature libraries and derived stats."""
from collections.abc import MutableMapping
import struct
from actor_media import build_actor_media
from build_game import actor_entry


HISTORIES = {'objects': 'object_variants', 'RACE': 'race_variants', 'CLAS': 'class_variants',
             'SPEL': 'spell_variants', 'LEVI': 'leveled_item_variants'}


def record_path(table, key):
    return 'records/' + table + '/' + key + '.record'


class RecordVersion:
    def __init__(self, source, record):
        self.sources, self.record = [source], record

    def active(self, disabled):
        return any(not source or source not in disabled for source in self.sources)

    def read(self):
        return repr((self.record.tag, self.record.flags,
                     [(tag, data) for tag, data in self.record.subs if tag != 'MWMD'])).encode()


class RecordInputs:
    def __init__(self, db, archive):
        self.db, self.archive = db, archive
        self.paths = {record_path(table, key): (table, key) for table, history in HISTORIES.items()
                      for key in db.get(history, {})}
        self.body_ids = [key for key, record in db['objects'].items()
                         if record.tag == 'BODY' or any(old.tag == 'BODY' for _, old in db.get('object_variants', {}).get(key, []))]
        self.body_set = set(self.body_ids)
        self.base_bodies = [db['objects'][key] for key in self.body_ids if db['objects'][key].tag == 'BODY']
        self.skin_paths = {}
        for key, chain in db.get('object_variants', {}).items():
            for _, body in chain:
                if body.tag == 'BODY' and not key.endswith('.1st') and body.get('BYDT')[1] == 0 and body.get('BYDT')[3] == 0:
                    self.skin_paths.setdefault((body.zstr('FNAM') or '').lower(), set()).add(record_path('objects', key))

    def versions(self, path):
        if path not in self.paths:
            # Logical record ids can contain colons and other characters that
            # are forbidden in filesystem asset names. Unchanged/missing record
            # dependencies have no source chain and never reach the archive.
            return [] if path.startswith('records/') else self.archive.versions(path)
        table, key = self.paths[path]
        return [RecordVersion(source, record) for source, record in self.db[HISTORIES[table]][key]]

    def value(self, table, record):
        if table != 'LEVI': return record
        entries, current = [], None
        for tag, data in record.subs:
            if tag == 'INAM': current = data.split(b'\0', 1)[0].decode('latin-1')
            elif tag == 'INTV' and current is not None:
                entries.append((int.from_bytes(data[:2], 'little'), current)); current = None
        return entries

    def view(self, choices, dependencies):
        view = dict(self.db)
        for table in HISTORIES:
            view[table] = TrackedRecords(self.db.get(table, {}), table, dependencies)
        for path, version in choices.items():
            if path not in self.paths: continue
            table, key = self.paths[path]
            if version is None: view[table].pop(key, None)
            else: view[table][key] = self.value(table, version.record)
        if any(path in self.paths and self.paths[path][0] == 'objects' and self.paths[path][1] in self.body_set for path in choices):
            view['_actor_bodies'] = [body for key in self.body_ids
                                     if (body := view['objects'].peek(key)) is not None and body.tag == 'BODY']
        else:
            view['_actor_bodies'] = self.base_bodies
        return view

    def skin_dependencies(self, record):
        if record.tag != 'NPC_': return set()
        race = (record.zstr('RNAM') or '').lower()
        return set(self.skin_paths.get(race, ()))

    def changed(self, dependencies):
        for path in dependencies:
            if path not in self.paths: continue
            versions = self.versions(path)
            if versions[0].sources != [''] or len({version.read() for version in versions}) > 1: return True
        return False


class TrackedRecords(MutableMapping):
    def __init__(self, values, table, dependencies):
        self.base, self.overrides, self.removed = values, {}, set()
        self.table, self.dependencies = table, dependencies

    def note(self, key):
        self.dependencies.add(record_path(self.table, str(key)))

    def get(self, key, default=None):
        self.note(key)
        return self.peek(key, default)

    def peek(self, key, default=None):
        if key in self.removed: return default
        return self.overrides[key] if key in self.overrides else self.base.get(key, default)

    def __getitem__(self, key):
        self.note(key)
        if key in self.removed: raise KeyError(key)
        return self.overrides[key] if key in self.overrides else self.base[key]

    def __contains__(self, key):
        self.note(key)
        return key not in self.removed and (key in self.overrides or key in self.base)

    def __setitem__(self, key, value):
        self.removed.discard(key); self.overrides[key] = value

    def __delitem__(self, key):
        if key not in self: raise KeyError(key)
        self.overrides.pop(key, None); self.removed.add(key)

    def __iter__(self):
        return (key for key in dict.fromkeys((*self.base, *self.overrides)) if key not in self.removed)

    def __len__(self):
        return sum(1 for _ in self)

    def values(self):
        return (self.peek(key) for key in self)


def prepare_actor_dependencies(converter, record, inputs):
    """Cheap record/mesh candidate scan before allocating any alternate rigs."""
    import npcstats
    from mwfiles import asset_name
    from npc import NpcBuilder
    dependencies = inputs.skin_dependencies(record)
    previous_levi = npcstats._LEVI
    try:
        view = inputs.view({}, dependencies)
        actor_entry(record, view)
        binary = converter.actor_nif_candidates(record)
        if record.tag == 'NPC_':
            builder = NpcBuilder(converter.arch, view['objects'], view['RACE'],
                                 view['_actor_bodies'], view)
            parts = builder.parts(record, (record.zstr('RNAM') or '').lower(), int.from_bytes(record.get('FLAG'), 'little') & 1)
            for part in parts:
                body = view['objects'].get(part.lower()) if part else None
                if body and body.zstr('MODL'): binary.add(asset_name('meshes/' + body.zstr('MODL')))
        npcstats.bind(view)
        for _, item in npcstats.npc_items(record):
            definition = view['objects'].get(item.lower())
            if definition and definition.zstr('MODL'): binary.add(asset_name('meshes/' + definition.zstr('MODL')))
        return inputs.changed(dependencies) or bool(binary & converter.arch.owned_names('.nif'))
    finally:
        npcstats._LEVI = previous_levi


def geometry_recipe(record, view, data, archive):
    """The inputs NpcBuilder/CreatureBuilder use to assemble a library, before posing."""
    from npc import NpcBuilder
    def model(key):
        entry = view['objects'].get(key.lower()) if key else None
        return entry.zstr('MODL') if entry is not None else None
    weapon = model(data.get('weapon'))
    if record.tag == 'CREA':
        scale = abs(struct.unpack('<f', record.get('XSCL'))[0]) if record.get('XSCL') else 1.0
        return (record.zstr('MODL'), weapon), [scale] * 3
    race_id = (record.zstr('RNAM') or '').lower()
    race = view['RACE'].get(race_id)
    if race is None: return ('missing-race',), [1.0] * 3
    female = int.from_bytes(record.get('FLAG'), 'little') & 1
    rd = race.get('RADT')
    height = abs(struct.unpack_from('<f', rd, 120 + 4 * female)[0])
    weight = abs(struct.unpack_from('<f', rd, 128 + 4 * female)[0])
    rig = 'beast' if struct.unpack_from('<i', rd, 136)[0] & 2 else (
        'female' if female and archive.exists('meshes/base_anim_female.nif') else 'base')
    builder = NpcBuilder(archive, view['objects'], view['RACE'], view['_actor_bodies'], view)
    parts = tuple(model(part) for part in builder.parts(record, race_id, female))
    return (rig, parts, weapon), [weight, weight, height]


def build_actor_dependencies(converter, record, version, baseline_key=None, inputs=None, prepared=False):
    """Reuse actor_media's source algebra for record and asset inputs together.

    Dependency discovery follows earlier item/leveled-list/spell selections as
    well as missing BODY records. Record views and leveled-item globals are
    restored after each probe, including failed conversion.
    """
    import npcstats
    inputs = inputs or RecordInputs(converter.db, converter.arch)
    previous_levi = npcstats._LEVI
    try:
        if not prepared and not prepare_actor_dependencies(converter, record, inputs): return None
        baseline_recipe = None

        def convert(choices, key):
            nonlocal baseline_recipe
            dependencies = inputs.skin_dependencies(record)
            view = inputs.view(choices, dependencies)
            binary = {path: choice for path, choice in choices.items() if path not in inputs.paths}
            from convert_cell import OUT, record_fingerprint
            snapshot = converter.actor_baselines.get((record_fingerprint(record), baseline_key))
            data = actor_entry(record, view)
            recipe, scale = geometry_recipe(record, view, data, converter.arch)
            if not choices: baseline_recipe = recipe
            if snapshot and not binary and (not choices or recipe == baseline_recipe) and converter.arch.dependencies_current(snapshot[1]):
                media, asset_dependencies = dict(snapshot[0]), dict(snapshot[1])
                # A stats/scale change with the same rig, BODY models and weapon
                # needs no second posing pass or copy of its library.
                media['scale'] = scale
            else:
                media, asset_dependencies = converter.convert_actor_media(record, binary, key, baseline_key, record_db=view)
            if key and snapshot and media['lib'] and snapshot[0]['lib'] and media['lib'] != snapshot[0]['lib']:
                target, original = OUT / media['lib'], OUT / snapshot[0]['lib']
                if target.read_bytes() == original.read_bytes():
                    # A stats-only change needs no second copy of the mesh file.
                    # The filename comes from this conversion's generated key.
                    assert media['lib'] == converter.library_path(key) and target.stem.startswith('asset_')
                    target.resolve().relative_to(OUT.resolve())
                    converter.library_aliases[media['lib']] = snapshot[0]['lib']
                    converter.libraries.discard(media['lib'])
                    converter.library_meshes[key] = converter.library_meshes[baseline_key or record.id.lower()]
                    target.unlink()
                    media['lib'] = snapshot[0]['lib']
            if key and snapshot and media['scale'] != snapshot[0]['scale']:
                media['replace'] = True
            media['actor'] = data
            asset_dependencies.update({path: '' for path in dependencies})
            return media, asset_dependencies

        return build_actor_media(inputs, record.id.lower(), version, convert, suffixes=('.nif', '.kf', '.record'), max_assets=1024)
    finally:
        npcstats._LEVI = previous_levi
