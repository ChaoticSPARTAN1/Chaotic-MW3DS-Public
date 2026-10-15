"""Real first-person robe sleeves must survive chest-slot conversion."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from firstperson import FirstPerson, ARM_SLOTS
from mwfiles import Archives, DATA_FILES, load_db
from npc import item_parts
from textures import TextureSet


def main():
    db, archive = load_db(), Archives()
    for plugin in ('Tribunal.esm', 'Bloodmoon.esm'):
        db['objects'].update(load_db(DATA_FILES / plugin)['objects'])
    with tempfile.TemporaryDirectory(prefix='mw3ds-firstperson-robes-') as temporary:
        converter = FirstPerson(db, archive, TextureSet(archive, 128), Path(temporary))
        checked = 0
        for record in db['objects'].values():
            if record.tag not in ('CLOT', 'ARMO'):
                continue
            for slot, male, female in item_parts(record):
                if slot in ARM_SLOTS:
                    continue
                authored = [converter.bodies.get(part.lower() + '.1st') for part in (male, female) if part]
                if not any(part is not None and part.zstr('MODL') for part in authored):
                    continue
                entry = converter.item_entry(record)
                assert str(slot) in entry.get('slots', {}), (record.id, slot)
                names = entry['slots'][str(slot)]
                assert any(names), record.id
                assert all(converter.pieces[name] for name in names if name), record.id
                checked += 1
        robe = converter.item_entry(db['objects']['extravagant_robe_01_t'])
        sleeves = robe['slots']['3'][0]
        assert sleeves.startswith('c_m_robe_extrav_1t.1st_'), sleeves
        meshes = converter.pieces[sleeves]
        assert len(meshes) == 4, len(meshes)
        assert all(len(mesh['pos']) and len(mesh['tris']) for mesh in meshes)
        # The ordinary third-person torso is not an implicit first-person part.
        shirt = converter.item_entry(db['objects']['common_shirt_01'])
        assert '3' not in shirt.get('slots', {}), shirt
        assert checked >= 63, checked
        print(f'first-person authored clothing: {checked} real slot attachments retained; owner robe has four sleeve meshes; third-person torso excluded PASS')


if __name__ == '__main__':
    main()
