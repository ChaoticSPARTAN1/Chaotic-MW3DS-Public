"""Scripted placeables use their NIF nodes for both drawing and collision."""
import numpy as np
import re

from actors import skeleton_export
from meshes import collision_triangles, extract_shapes


def scripted_objects(db, script_versions, object_versions):
    own, named = set(), set()
    command = r'(?:playgroup|loopgroup)'
    for name, source in script_versions(db):
        for line in source.replace('\r', '').split('\n'):
            line = line.split(';')[0]
            if re.match(r'(?i)\s*' + command + r'\b', line):
                own.add(name)
            match = re.search(r'(?i)"?([\w \'-]+?)"?\s*->\s*' + command + r'\b', line)
            if match:
                named.add(match.group(1).strip().lower())
    return {oid.lower() for oid, record in object_versions(db)
            if record.tag not in ('NPC_', 'CREA') and (oid.lower() in named
               or (record.zstr('SCRI') or '').lower() in own)}


def animation_groups(nif):
    marks = {}
    for block in nif.blocks:
        if block['type'] != 'NiTextKeyExtraData':
            continue
        for time, text in block['keys']:
            for line in text.replace('\r', '').split('\n'):
                if ':' in line:
                    group, event = (s.strip() for s in line.split(':', 1))
                    marks.setdefault(group, {})[event.lower()] = time
    groups = []
    for name, keys in marks.items():
        if 'start' in keys and 'stop' in keys:
            groups.append(dict(name=name, start=keys['start'], stop=keys['stop'],
                               loop_start=keys.get('loop start', keys['start']),
                               loop_stop=keys.get('loop stop', keys['stop'])))
    return sorted(groups, key=lambda g: (g['name'].lower() != 'idle', g['start']))


def export(arch, nif):
    groups = animation_groups(nif)
    if not groups:
        return None
    skeleton = skeleton_export(nif, groups)
    shapes = extract_shapes(arch, nif, bind_pose=True)
    if not any('raw' in shape for shape in shapes):
        return None
    for shape in shapes:
        if 'raw' in shape and not shape['skinned']:
            # This shape's own node is a bone, so its transform is applied by
            # the runtime pose, including every animated parent.
            shape['bone_index'] = skeleton['blocks'][shape['block']]
            shape['raw']['node'] = np.identity(4)
    collision = []
    for block, positions, triangles in collision_triangles(nif, parts=True) or []:
        collision.append((skeleton['blocks'][block], positions, triangles))
    return skeleton, shapes, collision
