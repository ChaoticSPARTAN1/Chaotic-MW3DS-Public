"""Creature variants retain their sound family; orphan records cannot replace DEFAULT."""
import struct
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from mwfiles import Record
from creature_sounds import add_generator, resolve_creature_sounds


def record(tag, name, **fields):
    return Record(tag, 0, [('NAME', name.encode() + b'\0')] +
                  [(key, value if isinstance(value, bytes) else value.encode() + b'\0')
                   for key, value in fields.items()])


class CreatureSounds(unittest.TestCase):
    def setUp(self):
        self.fish = record('CREA', 'slaughterfish', MODL='r\\fish.nif')
        self.small = record('CREA', 'small', CNAM='SlaughterFish', MODL='r\\small.nif')
        self.clone = record('CREA', 'clone', MODL='r/fish.nif')
        self.objects = {r.id: r for r in (self.fish, self.small, self.clone)}
        self.gen = {('slaughterfish', 5): 'fish roar', ('slaughterfish', 6): 'fish scream',
                    ('default', 5): 'default roar', ('default', 7): 'body fall medium'}

    def test_original_identity_precedes_variant_specific_generator(self):
        self.gen[('small', 5)] = 'wrong roar'
        self.assertEqual(resolve_creature_sounds(self.small, self.objects, self.gen)[5:7],
                         ['fish roar', 'fish scream'])

    def test_model_fallback_before_generic(self):
        self.assertEqual(resolve_creature_sounds(self.clone, self.objects, self.gen)[5:8],
                         ['fish roar', 'fish scream', 'body fall medium'])

    def test_named_defaults_not_overwritten_by_bloodmoon_orphans(self):
        for name, sound in [('DEFAULT0005', 'Default Roar'), ('BM_werewolf_skaal0005', 'were roar')]:
            add_generator(self.gen, record('SNDG', name, DATA=struct.pack('<I', 5), SNAM=sound))
        self.assertEqual(self.gen[('default', 5)], 'default roar')

    def test_explicit_creature_override_is_retained(self):
        add_generator(self.gen, record('SNDG', 'custom', DATA=struct.pack('<I', 5),
                                       CNAM='SLAUGHTERFISH', SNAM='New Fish Roar'))
        self.assertEqual(resolve_creature_sounds(self.small, self.objects, self.gen)[5], 'new fish roar')

    def test_missing_model_and_identity_use_default(self):
        unknown = record('CREA', 'unknown')
        self.assertEqual(resolve_creature_sounds(unknown, {}, self.gen)[5:8],
                         ['default roar', '', 'body fall medium'])


if __name__ == '__main__':
    unittest.main()
