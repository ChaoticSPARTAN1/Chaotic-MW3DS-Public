"""Resolve creature sound identities before falling back to generic sounds."""
import struct


def add_generator(generators, record):
    raw = record.get('DATA')
    sound = record.zstr('SNAM')
    if not raw or len(raw) < 4 or not sound:
        return
    kind = struct.unpack_from('<I', raw)[0]
    creature = (record.zstr('CNAM') or '').lower()
    # Bloodmoon contains orphan sound generators with no CNAM, including
    # werewolf voices. They must not replace the named DEFAULT generators.
    if not creature and not (record.id or '').lower().startswith('default'):
        return
    if kind < 8:
        generators[(creature or 'default', kind)] = sound.lower()


def resolve_creature_sounds(record, objects, generators):
    identity = (record.zstr('CNAM') or record.id).lower()
    model = (record.zstr('MODL') or '').replace('/', '\\').lower()
    result = []
    for kind in range(8):
        sound = generators.get((identity, kind))
        if sound is None and model:
            # Some variants omit CNAM but share the original creature's model.
            for other in objects.values():
                if other.tag != 'CREA' or (other.zstr('MODL') or '').replace('/', '\\').lower() != model:
                    continue
                other_id = (other.zstr('CNAM') or other.id).lower()
                sound = generators.get((other_id, kind))
                if sound is not None:
                    break
        result.append(sound if sound is not None else generators.get(('default', kind), ''))
    return result
