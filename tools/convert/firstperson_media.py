"""Independent source choices for first/third-person pieces and FP animations."""
import struct
import hashlib
import json

from actor_media import build_actor_media
from actors import skeleton_export, write_skeleton_list
from firstperson import FirstPerson, SKELETONS, ITEM_TAGS, fp_groups, write_piece
from npc import item_parts
from mwfiles import asset_name


def build_firstperson_media(baseline):
    """Run after baseline.write(), which removes stale first-person output files."""
    archive = baseline.arch
    owned = archive.owned_names('.nif') | archive.owned_names('.kf')
    if not owned:
        return []
    human = {asset_name(path) for path in SKELETONS}
    wolf = {asset_name('meshes/wolf/' + path) for path in ('skin.1st.nif', 'xskin.1st.nif', 'xskin.1st.kf')}
    recipes = dict(baseline.recipes)
    recipes['skeletons.skl'] = ('human_skeleton', ())
    recipes['wolf.skl'] = ('wolf_skeleton', ())
    rows = []
    for name, recipe in sorted(recipes.items()):
        method, args = recipe[:2]
        source_name = recipe[2] if len(recipe) > 2 else name
        skeleton = name.endswith('.skl')
        roots = (human if method == 'human_skeleton' else wolf if method in ('wolf_skeleton', 'werewolf_parts')
                 else {asset_name('meshes/bloodsplat.nif')} if method == 'blood'
                 else {asset_name('meshes/' + args[0])} | (human if method == 'piece' else set()))
        if not roots & owned:
            continue
        filename = name if skeleton else name + '.fpm'

        def convert(choices, key):
            selected = archive.with_versions(choices)
            fresh = FirstPerson(baseline.db, selected, baseline.textures, baseline.out)
            with selected.capture_dependencies() as dependencies:
                mesh = None
                rigs = None
                if method == 'human_skeleton':
                    nifs = [fresh.nif(path) for path in SKELETONS]
                    if all(nif is not None for nif in nifs):
                        rigs = [skeleton_export(nif, fp_groups(nif)) for nif in nifs]
                elif method == 'wolf_skeleton':
                    fresh.werewolf_parts()
                    if getattr(fresh, 'wolf_skeleton', None): rigs = [fresh.wolf_skeleton]
                else:
                    getattr(fresh, method)(*args)
                    mesh = fresh.pieces.get(source_name)
            file = (key + ('.skl' if skeleton else '.fpm') if key else filename) if rigs or mesh else ''
            if key and file:
                if rigs:
                    with open(baseline.out / file, 'wb') as output:
                        output.write(b'MWS1' + struct.pack('<I', len(rigs)))
                        write_skeleton_list(output, rigs)
                else:
                    write_piece(baseline.out / file, mesh)
            return {'file': file}, dependencies

        row = build_actor_media(archive, filename, 0, convert)
        if row:
            row.pop('version')
            rows.append(row)
    return rows


def build_firstperson_record_variants(baseline, objects):
    """Retain item-model and clothing attachment metadata for earlier records.

    Earlier pieces have a private namespace so two models with the same basename
    cannot overwrite each other. Their recipes also take part in binary source
    profiles. BODY/race record choices are a separate dependency layer.
    """
    rows = []
    for item, chain in sorted(baseline.db.get('object_variants', {}).items()):
        if item not in objects or not any(record.tag in ITEM_TAGS for _, record in chain):
            continue
        signatures = {json.dumps([record.tag, record.zstr('MODL'),
                      item_parts(record) if record.tag in ('ARMO', 'CLOT') else []]) for _, record in chain}
        if len(signatures) == 1 and chain[0][0] == '':
            continue
        versions = []
        for version, (source, record) in enumerate(chain):
            fresh = FirstPerson(baseline.db, baseline.arch, baseline.textures, baseline.out)
            first = fresh.item_entry(record)
            third = fresh.third_item_entry(record)
            if version < len(chain) - 1:
                prefix = 'record_' + hashlib.sha256((item + ':' + str(version)).encode()).hexdigest()[:16] + '_'
                names = {}
                for name, meshes in fresh.pieces.items():
                    if not meshes: continue
                    alias = prefix + name
                    if len(alias) > 180:
                        alias = prefix + hashlib.sha256(name.encode()).hexdigest()[:24]
                    names[name] = alias
                    baseline.pieces[alias] = meshes
                    baseline.recipes[alias] = (*fresh.recipes[name][:2], name)
                if first.get('model'): first['model'] = names[first['model']]
                for pair in first.get('slots', {}).values():
                    pair[:] = [names.get(name, '') for name in pair]
                for pair in third.values():
                    pair[:] = [names.get(name, '') for name in pair]
            versions.append({'source': source, 'first': first, 'third': third})
        rows.append({'id': item, 'versions': versions})
    return rows
