"""Synthetic format and safety tests; contains no owned game/save assets."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import types
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'convert'))
from openmw_reader import Cursor, FormatError, Record, inventory, lua_value, records, refid, unpack
from openmw_import import ReferenceMap, active_spells, audit_content, compact_cells, convert, dynamic_content, read_json, supplement_record

def sid(s): return b'\x02'+s.encode()
def rec(tag,subs):
    data=b''.join(struct.pack('<4sI',t.encode(),len(b))+b for t,b in subs)
    return struct.pack('<4sIII',tag.encode(),len(data),0,0)+data

class ReaderTests(unittest.TestCase):
    def test_refids(self):
        self.assertEqual(refid(sid('AbC')),'abc')
        self.assertEqual(refid(b'\x01'+struct.pack('<I',3)+b'AbC'),'abc')
        self.assertEqual(refid(b'\x06'+struct.pack('<ii',-3,4)),('exterior',-3,4))
        self.assertEqual(refid(b'\x03'+struct.pack('<Ii',0x123456,17)),('form',0x123456,17))
    def test_refid_bad_size(self):
        for data in [b'',b'\x00bad',b'\x01\x04\0\0\0abc',b'\x06\0',b'\xff']:
            with self.subTest(data=data),self.assertRaises(FormatError):refid(data)
    def test_nonfinite(self):
        with self.assertRaises(FormatError):unpack('<f',struct.pack('<f',float('nan')))
    def test_compressed_size_must_match(self):
        import zlib
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)/'data';p.write_bytes(b'MWZ1'+struct.pack('<I',2)+zlib.compress(b'{"large":true}'))
            with self.assertRaises(FormatError):read_json(p)
    def test_framing(self):
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)/'test';p.write_bytes(rec('TES3',[('FORM',struct.pack('<I',34))]))
            self.assertEqual(next(records(p)).first('FORM'),struct.pack('<I',34))
            for blob in [p.read_bytes()[:-1],b'TES3',rec('TES3',[]) + b'x']:
                p.write_bytes(blob)
                with self.assertRaises(FormatError):list(records(p))
    def test_inventory_equipment_bounds(self):
        for tag,data in [('EQUI',struct.pack('<ii',0,1)),('EQIP',struct.pack('<Iii',1,0,1))]:
            with self.assertRaises(FormatError):inventory(Cursor([(tag,data)]))
    def test_lua_inert_pairs(self):
        data=b'\0\3\x23key\0'+struct.pack('<d',8)+b'\4'
        self.assertEqual(lua_value(data),{'table':[['key',8.0]]})
    def test_lua_rejects_unknown_truncation_and_trailing(self):
        for data in [b'\x01',b'\0\x1f',b'\0\x21',b'\0\2\1x',b'\0\3']:
            with self.subTest(data=data),self.assertRaises(FormatError):lua_value(data)
    def test_unsupported_format_before_data_access(self):
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)/'save'
            for form in [26,35,40]:
                p.write_bytes(rec('TES3',[('FORM',struct.pack('<I',form))]))
                with self.assertRaisesRegex(FormatError,'unsupported'):convert(p,Path(td)/'absent',[])

class ConversionTests(unittest.TestCase):
    def test_compact_cells_keeps_scope_and_groups(self):
        save=dict(refs=[dict(c='room',i=2,id='item')],scripts=[dict(name='global'),dict(name='object',ref_c='room')])
        compact_cells(save)
        self.assertEqual(save['version'],2);self.assertEqual(save['refs'],[])
        self.assertEqual(save['scripts'],[dict(name='global')])
        cell=json.loads(save['cell_states'][0]['state'])
        self.assertEqual(cell['refs'][0]['id'],'item');self.assertEqual(cell['scripts'][0]['name'],'object')
    def test_content_must_exist_and_match_order(self):
        pack=types.SimpleNamespace(load_order=['base.esm','b.esp','a.esp'])
        audit=dict(blockers=[],warnings=[])
        audit_content(pack,['base.esm','a.esp','b.esp','c.esp'],audit)
        self.assertIn('content-not-converted:c.esp',audit['blockers'])
        self.assertIn('content-load-order-mismatch',audit['blockers'])
    def test_player_made_spell(self):
        record=Record('SPEL',[('NAME',sid('$dynamic1')),('FNAM',b'Flight'),
                       ('SPDT',struct.pack('<iii',0,12,0)),('ENAM',struct.pack('<hbbiiiii',10,-1,-1,0,0,60,2,5))])
        pack=types.SimpleNamespace(spells={},objects={});save={};audit={'blockers':[]}
        dynamic_content([record],pack,save,audit)
        self.assertEqual(save['made_spells'][0]['effects'],[[10,-1,-1,2,5,60,0]])
        self.assertEqual(save['made_spells'][0]['cost'],12)
        self.assertFalse(audit['blockers'])
    def test_supplement_exact_tool_stats(self):
        pack=types.SimpleNamespace(objects={'tool':dict(id='tool',type='LOCK',quality=1)})
        r=Record('LOCK',[('LKDT',struct.pack('<fifi',.25,500,1.5,25)),('FNAM',b'Rare pick')])
        got=supplement_record('rare',r,pack)
        self.assertEqual((got['base'],got['quality'],got['uses'],got['value']),('tool',1.5,25,500))
    def test_supplement_rejects_script_and_enchantment(self):
        for tag in ['SCRI','ENAM']:
            self.assertIsNone(supplement_record('x',Record('PROB',[(tag,b'x')]),None))
    def test_supplement_weapon_requires_matching_subtype(self):
        r=Record('WEAP',[('WPDT',struct.pack('<fiHHffH6BI',5,20,3,500,1.5,1,10,1,60,1,60,1,5,1))])
        pack=types.SimpleNamespace(objects={'mace':dict(id='mace',type='WEAP',wtype=3)})
        got=supplement_record('club',r,pack)
        self.assertEqual((got['subtype'],got['health'],got['damage']),(3,500,[1,60,1,60,1,5]))
        pack.objects['mace']['wtype']=0
        self.assertIsNone(supplement_record('club',r,pack))
    def test_reference_uses_original_placement_not_moved_position(self):
        m=ReferenceMap.__new__(ReferenceMap)
        m.masters=['base.esm'];m.links={};m.refs={('base.esm',7):dict(id='chair',pos=[1,2,3,0,0,0],file='room',deleted=False)}
        m.pack=types.SimpleNamespace(refs=lambda _: [dict(id='chair',pos=[1,2,3])])
        self.assertEqual(m.link((7,0))[:2],('room',0))
        self.assertIsNone(m.link((8,0)))
        with self.assertRaises(FormatError):m.link((7,2))
    def test_active_spell_old_type_flags(self):
        subs=[('ID__',sid('spell')),('CAST',struct.pack('<i',1)),('DISP',b'Name'),('TYPE',struct.pack('<i',4))]
        self.assertEqual(active_spells(subs,31)[0]['flags'],17)

if __name__=='__main__':unittest.main()
