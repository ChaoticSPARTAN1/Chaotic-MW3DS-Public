"""Import OpenMW .omwsave into this engine's save format, without editing inputs.

python tools/convert/openmw_import.py SAVE --data DATA --source-dir 'Data Files' --out NEW_FOLDER

The output folder must not exist. Outputs include the converted save, an exact
source backup, audit report and inert Lua-state sidecar. No files are installed.
FORM 27..34 are supported. The actual engine load/roundtrip is a separate gate.
"""
from __future__ import annotations
import argparse
import collections
import hashlib
import json
import math
from pathlib import Path
import shutil
import struct
import time
import zlib

from openmw_reader import Cursor, FormatError, Record, inventory, lua_value, object_state, records, refid, text, unpack

SKILLS = ('block armorer mediumarmor heavyarmor bluntweapon longblade axe spear athletics enchant destruction '
          'alteration illusion conjuration mysticism restoration alchemy unarmored security sneak acrobatics '
          'lightarmor shortblade marksman mercantile speechcraft handtohand').split()
ITEM_TYPES = {'ALCH','APPA','ARMO','BOOK','CLOT','INGR','LIGH','LOCK','MISC','PROB','REPA','WEAP'}


def read_json(path):
    b = Path(path).read_bytes()
    if b[:4] == b'MWZ1':
        size = unpack('<I', b[4:8])
        if size > 64*1024*1024: raise FormatError('Data JSON too large')
        dec=zlib.decompressobj();b=dec.decompress(b[8:],size+1)
        if len(b)!=size or not dec.eof or dec.unused_data:raise FormatError('Data JSON length/stream mismatch')
    return json.loads(b)


def save_json(path, data):
    Path(path).write_text(json.dumps(data, ensure_ascii=False, indent=2, allow_nan=False)+'\n', encoding='utf-8')


def compact_cells(save):
    cells={}
    for r in save['refs']:cells.setdefault(r['c'],dict(refs=[],scripts=[]))['refs'].append(r)
    globals_=[]
    for s in save['scripts']:
        if s.get('ref_c') and not s.get('item'):cells.setdefault(s['ref_c'],dict(refs=[],scripts=[]))['scripts'].append(s)
        else:globals_.append(s)
    save['cell_states']=[dict(cell=k,state=json.dumps(v,ensure_ascii=False,separators=(',',':'),allow_nan=False)) for k,v in cells.items()]
    save['refs']=[];save['scripts']=globals_;save['version']=2


def first(subs, tag, default=None):
    return next((b for t,b in subs if t == tag), default)


def number(subs, tag, fmt='<i', default=0):
    b = first(subs, tag)
    return default if b is None else unpack(fmt, b)


class Pack:
    def __init__(self, data):
        self.data = Path(data)
        self.game = read_json(self.data/'game.json')
        self.objects, self.scripts, self.journal, self.actors = {}, {}, {}, {}
        for pattern,key,target in [('game_objects_*.json','objects',self.objects),
                                   ('game_scripts_*.json','scripts',self.scripts),
                                   ('game_journal_*.json','journal',self.journal)]:
            for p in sorted(self.data.glob(pattern)): target.update(read_json(p)[key])
        self.spells = read_json(self.data/'game_spells.json')['spells']
        for p in sorted(self.data.glob('game_actors_*.json')):
            for actor in read_json(p)['actors']: self.actors[actor['id'].lower()] = actor
        self.races = {r['id'].lower():r for r in read_json(self.data/'game_races.json')['races']}
        self.classes = {r['id'].lower():r for r in read_json(self.data/'game_classes.json')['classes']}
        self.signs = {r['id'].lower():r for r in read_json(self.data/'game_birthsigns.json')['birthsigns']}
        self.cells = {c['file']:c for c in self.game['cells']}
        self.cell_ids = {('exterior',*c['grid']) if not c.get('interior') else c['name'].lower():c['file']
                         for c in self.game['cells']}
        self.paths = {p.stem:p for p in (self.data/'cells').glob('*/*.json')}
        self._refs = {}
        load = read_json(self.data/'load-order.json') if (self.data/'load-order.json').exists() else {}
        self.load_order = load.get('load_order', [])
        catalog = read_json(self.data/'mod-catalog.json') if (self.data/'mod-catalog.json').exists() else {}
        self.mods = {m['name'].lower():m for m in catalog.get('mods',[])}

    def cell(self, id_):
        if isinstance(id_,list): id_ = tuple(id_)
        if id_ not in self.cell_ids: raise FormatError(f'Cell absent from pack: {id_}')
        return self.cell_ids[id_]

    def refs(self, file):
        if file not in self._refs:
            self._refs[file] = read_json(self.paths[file])['refs'] if file in self.paths else []
        return self._refs[file]

    def script(self, name, values, **scope):
        script = self.scripts.get(name.lower())
        if not script: return None
        return dict(name=script['name'], locals=[values.get(v.lower(),0) for _,v in script['locals']],
                    running=1, item='', **scope)


def player_stats(c):
    factions = {}
    while c.is_('FACT'):
        id_ = refid(c.take('FACT'))
        factions[id_] = dict(expelled=c.number('FAEX'), rank=c.number('FARA',default=-1), rep=c.number('FARE'))
    disp = c.number('DISP'); c.optional('DISM')
    skills = [c.stat() for _ in range(27)]
    metadata = []
    while c.at < len(c.subs) and not c.is_('STBA'):
        metadata.append(c.subs[c.at]); c.at += 1
    attrs = [c.stat() for _ in range(8)]
    dynamic = [c.stat() for _ in range(3)]
    rest = c.subs[c.at:]
    return dict(factions=factions,disp=disp,skills=skills,attributes=attrs,dynamic=dynamic,metadata=metadata,rest=rest)


def active_spells(subs, version):
    groups, cur = [], None
    for t,b in subs:
        if t == 'ID__': cur=[];groups.append(cur)
        if cur is not None: cur.append((t,b))
        if t == 'LAST': cur=None
    out=[]
    for group in groups:
        c=Cursor(group);src=refid(c.take('ID__'))
        c.optional('SPID');c.take('CAST');display=text(c.take('DISP'))
        if c.is_('TYPE'):
            flags={0:1,1:12,2:2,3:4,4:17}.get(c.number('TYPE'),0)
        else: flags=c.number('FLAG','<I')
        item=c.optional('ITEM');worsen=c.number('WORS',default=-1);c.optional('TIME')
        effects=[]
        while c.is_('MGEF'):
            effect=unpack('<i',c.take('MGEF'));arg=c.number('ARG_',default=-1)
            mag=unpack('<f',c.take('MAGN'));c.optional('MAGN');c.optional('MAGN')
            duration=c.number('DURA','<f');index=c.number('EIND');left=c.number('LEFT','<f')
            ef=c.number('FLAG','<I')
            effects.append(dict(effect=effect,arg=arg,mag=mag,duration=duration,left=left,flags=ef,index=index))
        out.append(dict(id=src,display=display,flags=flags,item=item.hex() if item else None,
                        worsenings=worsen,effects=effects))
    return out


def creation_stats(race, cls, female, skill_specs):
    attrs=[race['attributes'][i][int(female)]+(10 if i in cls['attributes'] else 0) for i in range(8)]
    skills=[5+25*cls['major'].count(s)+10*cls['minor'].count(s)
            +(5 if skill_specs[s].get('specialization')==cls['specialization'] else 0) for s in range(27)]
    for s,b in race['skill_bonus']: skills[s]+=b
    return attrs,skills


def custom_class(r):
    v=unpack('<15i',r.first('CLDT'))
    return dict(name=text(r.first('FNAM',b'Imported class')),description=text(r.first('DESC',b'')),
                attributes=list(v[:2]),specialization=v[2],minor=list(v[3:13:2]),major=list(v[4:13:2]))


def decode_lua(scripts, scope):
    out=[]
    for s in scripts:
        value=None;error=None
        try: value=lua_value(s['data'])
        except (ValueError,UnicodeError,OverflowError) as e: error=str(e)
        out.append(dict(scope=scope,path=s['path'],bytes=len(s['data']),hex=s['data'].hex(),value=value,
                        decodeError=error,timers=len(s['timers']),timerState=[dict(raw=t['raw'].hex(),callback=t['callback'],data=t['data'].hex()) for t in s['timers']]))
    return out


def lua_table(value):
    if not isinstance(value,dict) or 'table' not in value: return {}
    return {k:v for k,v in value['table'] if isinstance(k,(str,int,float))}


def convert_player(rs, pack, version, audit):
    play=next(r for r in rs if r.tag=='PLAY');c=Cursor(play.subs)
    obj=object_state(c);inv,worn,magnitudes,selected=inventory(c);npc=player_stats(c)
    record=next(r for r in rs if r.tag=='NPC_' and refid(r.first('NAME'))=='player')
    race=refid(record.first('RNAM'));cls=refid(record.first('CNAM'));female=bool(number(record.subs,'FLAG')&1)
    if race not in pack.races: raise FormatError(f'Player race missing: {race}')
    classdef=pack.classes.get(cls);custom=None
    if not classdef:
        cl=next((r for r in rs if r.tag=='CLAS' and refid(r.first('NAME'))==cls),None)
        if not cl: raise FormatError(f'Player class missing: {cls}')
        custom=custom_class(cl);classdef=custom;cls='$custom'
    # Locate the player cell through its mandatory LKEP marker, not an inventory NAME.
    at=next(i for i,(t,b) in enumerate(play.subs) if t=='LKEP')
    cellid=refid(play.subs[at-1][1]) if version>=27 else text(play.subs[at-1][1]).lower()
    if version<27 and play.subs[at-1][0]=='CIDX': cellid=('exterior',*unpack('<ii',play.subs[at-1][1]))
    file=pack.cell(cellid)
    sign=refid(first(play.subs[at:],'SIGN'))
    if sign and sign not in pack.signs: raise FormatError(f'Birthsign missing: {sign}')
    base_attrs,base_skills=creation_stats(pack.races[race],classdef,female,pack.game['skills'])
    stats=dict(name=text(record.first('FNAM')),race=race,**{'class':cls},female=int(female),birthsign=sign,
               head=refid(record.first('BNAM')),hair=refid(record.first('KNAM')),
               level=number(npc['rest'],'LEVL',default=1),level_progress=number(npc['metadata'],'LPRO'),
               attr_bonus=[round(v['base'])-b for v,b in zip(npc['attributes'],base_attrs)],
               skill_bonus=[round(v['base'])-b for v,b in zip(npc['skills'],base_skills)],
               attr_damage=[v['damage'] for v in npc['attributes']],skill_damage=[v['damage'] for v in npc['skills']],
               attr_ups=list(unpack('<8i',first(npc['metadata'],'INCR',b'\0'*32))),
               skill_progress=[v['progress'] for v in npc['skills']],books_read=[refid(b) for t,b in npc['metadata'] if t=='USED'],
               health_bonus=npc['dynamic'][0]['base']-math.floor((base_attrs[0]+base_attrs[5])/2),
               bars=[v for s in npc['dynamic'] for v in (s['current'],s['base']+s['mod'])],
               spells=list(dict.fromkeys([refid(b) for b in record.all('NPCS')]+[refid(b) for t,b in npc['rest'] if t=='SPEL'])),
               selected_spell=refid(first(npc['rest'],'SLCT',b'\0')))
    if custom: stats['custom_class']=custom
    inherent=set(pack.races[race].get('spells',[]))|set(pack.signs.get(sign,{}).get('spells',[]))
    stats['spells']=[s for s in stats['spells'] if s not in inherent]
    stats['powers_used']={}
    for i,(t,b) in enumerate(npc['rest'][:-1]):
        if t=='USED' and npc['rest'][i+1][0]=='TIME':
            hour,day=unpack('<fi',npc['rest'][i+1][1]);stats['powers_used'][refid(b)]=day
    save=dict(version=1,cell=file,feet=list(obj['pos'][:3]),yaw=obj['pos'][5],pitch=obj['pos'][0+3],
              time=0,hour=9,controls=1,jumping=1,fighting=1,magic=1,menus=63,stats=stats,
              inventory=[],effects=[],journal=[],journal_index={},quests_finished=[],globals={},refs=[],scripts=[],
              bounty=number(npc['metadata'],'BOUN'),reputation=number(npc['metadata'],'REPU'),
              faction_ranks={k:v['rank'] for k,v in npc['factions'].items() if v['rank']>=0},
              faction_rep={k:v['rep'] for k,v in npc['factions'].items()},
              expelled=[k for k,v in npc['factions'].items() if v['expelled']],last_outside=list(unpack('<3f',play.subs[at][1])),
              corprus_since=-1,corprus_gains=[0]*8)
    for i,item in enumerate(inv):
        if not isinstance(item['id'],str): raise FormatError('Unsupported player inventory RefId')
        entry=dict(id=item['id'],count=item['count'],equipped=int(i in worn))
        for key in ['condition','soul','charge']:
            if key in item:entry[key]=item[key]
        save['inventory'].append(entry)
        o=pack.objects.get(item['id'])
        if item['locals'] and o and o.get('script'):
            sc=pack.script(o['script'],item['locals'])
            if sc:sc['item']=item['id'];save['scripts'].append(sc)
    active=active_spells(npc['rest'],version)
    # Subtract the actual saved equipment/ability modifiers, not newly rolled values.
    accounted=[0.0]*8
    for spell in active:
        for e in spell['effects']:
            if e['effect'] in (17,79,85) and 0<=e['arg']<8:
                accounted[e['arg']]+=(1 if e['effect']==79 else -1)*e['mag']
            if spell['flags']&1 and e['left']>0:
                attr=e['arg'] if e['effect'] in (17,22,74,79,85) else -1
                skill=e['arg'] if e['effect'] in (21,26,78,83,89) else -1
                save['effects'].append(dict(e=e['effect'],attr=attr,skill=skill,mag=e['mag'],left=e['left'],src=spell['display']))
    residual=[round(a['mod']-known) for a,known in zip(npc['attributes'],accounted)]
    save['corprus_gains']=residual
    if 'corprus' in stats['spells']:
        # The importer cannot infer a future daily worsening schedule from a cured save.
        audit['warnings'].append('Active Corprus schedule requires review before installation.')
        audit['blockers'].append('active-corprus-schedule')
    elif 'corprus immunity' in stats['spells']:save['corprus_since']=-2
    audit['persistentAttributeModifiers']=residual
    audit['sourcePlayer']=dict(name=stats['name'],level=stats['level'],attributes=npc['attributes'],skills=npc['skills'],
                               dynamic=npc['dynamic'],inventoryStacks=len(inv),worn=len(worn),activeSpells=active)
    if first(play.subs[at:],'MARK') is not None:
        mi=next(i for i in range(at,len(play.subs)) if play.subs[i][0]=='MARK')
        mark=unpack('<6f',play.subs[mi][1]);marked=refid(play.subs[mi+1][1])
        save['mark']=dict(cell=pack.cell(marked),pos=list(mark[:3]),yaw=mark[5])
    lua=decode_lua(obj['lua'],'player')
    for i,item in enumerate(inv):lua+=decode_lua(item['lua'],f'player-inventory:{i}:{item["id"]}')
    for s in lua:
        t=lua_table(s['value'])
        if s['path'].lower()=='scripts/perfectionist/main.lua':
            start=lua_table(t.get('startSkills'))
            if t.get('currentLevel')==stats['level'] and all(k in start for k in SKILLS):
                stats['skill_level_start']=[round(start[k]) for k in SKILLS];stats['skill_tracker_ready']=True
            else:audit['warnings'].append('Perfectionist skill baseline could not be restored.')
        if s['path'].lower()=='scripts/completionist/main.lua':
            manual=lua_table(t.get('manualCompletion'));save['completion_manual']=[str(k).lower() for k,v in manual.items() if v is True]
    return save,lua


def dynamic_content(rs,pack,save,audit):
    """Player-made spells and potions use the existing native save schema."""
    save['made_spells']=[];save['potions']=[]
    for r in rs:
        if r.tag not in ('SPEL','ALCH'):continue
        id_=refid(r.first('NAME'))
        if id_ in (pack.spells if r.tag=='SPEL' else pack.objects):continue
        fx=[]
        for raw in r.all('ENAM'):
            e,skill,attr,range_,area,duration,lo,hi=unpack('<hbbiiiii',raw)
            fx.append([e,skill,attr,lo,hi,duration,range_])
        name=text(r.first('FNAM',id_.encode()))
        if r.tag=='SPEL':
            type_,cost,flags=unpack('<iii',r.first('SPDT'))
            if type_!=0:audit['blockers'].append('unsupported-dynamic-spell-type:'+id_);continue
            save['made_spells'].append(dict(id=id_,name=name,cost=cost,effects=fx))
            pack.spells[id_]=dict(id=id_,name=name,type=0,cost=cost,effects=[])
        else:
            weight,value,flags=unpack('<fii',r.first('ALDT'))
            save['potions'].append(dict(id=id_,name=name,value=value,weight=weight,
                                        icon=text(r.first('TEXT',b'')),icon_ix=-1,
                                        effects=[[e[0],e[1],e[2],e[3],e[5]] for e in fx]))
            pack.objects[id_]=dict(id=id_,name=name,type='ALCH',script='',weight=weight,value=value)


def audit_content(pack,masters,audit):
    saved=[m.lower() for m in masters if m.lower().endswith(('.esm','.esp'))]
    converted=[m.lower() for m in pack.load_order]
    missing=[m for m in saved if m not in converted]
    extras=[m for m in converted if m not in saved]
    common=[m for m in converted if m in saved]
    audit['contentProfile']=dict(missing=missing,extra=extras,loadOrderMatches=common==saved)
    audit['blockers'] += ['content-not-converted:'+m for m in missing]
    if common!=[m for m in saved if m in converted]:audit['blockers'].append('content-load-order-mismatch')
    if extras:audit['warnings'].append('Additional converted content may change future play: '+', '.join(extras))


class ReferenceMap:
    """Content identity -> pack reference by original ID and placement.

    Save positions are never used to guess a reference: moved objects are linked
    through their original source master, with ambiguous matches quarantined.
    """
    def __init__(self, pack, masters, source_dirs, audit):
        self.pack,self.masters,self.refs,self.links=pack,masters,{},{}
        available={}
        for folder in [pack.data/'mod-sources',*map(Path,source_dirs)]:
            if folder.is_dir():
                for p in folder.iterdir():
                    if p.suffix.lower() in ('.esm','.esp') and p.is_file():available.setdefault(p.name.lower(),p)
        self.raw_records={}
        for name in masters:
            if not name.lower().endswith(('.esm','.esp')):continue
            path=available.get(name.lower())
            if not path:
                audit['blockers'].append('missing-source-master:'+name);continue
            parents=[]
            for record in records(path,{'TES3','CELL','PROB','LOCK','REPA','WEAP','CLOT'}):
                if record.tag=='TES3':parents=[text(b).lower() for b in record.all('MAST')];continue
                if record.tag in ('PROB','LOCK','REPA','WEAP','CLOT'):
                    self.raw_records[text(record.first('NAME')).lower()]=record;continue
                data=record.first('DATA');flags,gx,gy=unpack('<Iii',data)
                cell=text(record.first('NAME',b'')).lower() if flags&1 else ('exterior',gx,gy)
                file=pack.cell_ids.get(cell)
                if not file:continue
                groups=[]
                for t,b in record.subs:
                    if t=='FRMR':groups.append([(t,b)])
                    elif groups:groups[-1].append((t,b))
                for ss in groups:
                    raw=unpack('<I',ss[0][1]);hi=raw>>24
                    if hi>len(parents):
                        audit.setdefault('invalidSourceReferences',[]).append(dict(master=name,index=raw,cell=file))
                        continue # Never guess an invalid master. A needed link will be quarantined below.
                    origin=parents[hi-1] if hi else name.lower()
                    id_=first(ss,'NAME');pos=first(ss,'DATA')
                    if id_ is None or pos is None:continue
                    self.refs[(origin,raw&0xffffff)]=dict(id=text(id_).lower(),pos=unpack('<6f',pos),file=file,
                                                       deleted=first(ss,'DELE') is not None)
        audit['sourceReferenceCount']=len(self.refs)

    def link(self, refnum):
        index,master=refnum
        if master<0:return None
        if master>=len(self.masters):raise FormatError('Reference master index outside header')
        key=(self.masters[master].lower(),index)
        if key in self.links:return self.links[key]
        source=self.refs.get(key);result=None
        if source and not source['deleted']:
            matches=[(i,r) for i,r in enumerate(self.pack.refs(source['file'])) if r.get('lev',r['id']).lower()==source['id']
                     and max(abs(a-b) for a,b in zip(r['pos'],source['pos'][:3]))<0.75]
            if len(matches)>1:
                # Identical colocated references retain the converter/source encounter order.
                # Refuse a group with differing ownership/count/charge or a changed cardinality.
                peers=[k for k,s in self.refs.items() if not s['deleted'] and s['file']==source['file'] and s['id']==source['id']
                       and max(abs(a-b) for a,b in zip(s['pos'][:3],source['pos'][:3]))<0.75]
                fields=('id','count','owner','ofac','orank','soul','charge','lock','trap')
                if len(peers)==len(matches) and len({tuple(r.get(f) for f in fields) for i,r in matches})==1:
                    matches=[matches[peers.index(key)]]
            if not matches and source['id'] in self.pack.actors:
                matches=[(i,r) for i,r in enumerate(self.pack.refs(source['file'])) if r['id'].lower()==source['id']
                         and max(abs(a-b) for a,b in zip(r['pos'][:2],source['pos'][:2]))<0.75
                         and abs(r['pos'][2]-source['pos'][2])<128]
                # Existing actor floor corrections may raise Z, but cannot change its XY identity.
                if len(matches)!=1:matches=[]
            if len(matches)==1:
                i,r=matches[0];result=(source['file'],i,r)
        self.links[key]=result
        return result


def convert_world(rs,pack,links,save,audit,lua):
    missing=[];seen={};dynamic=[];counts=collections.Counter()
    spawned_actors={};spawn_ids=set()
    for r in rs:
        if r.tag!='CSTA':continue
        file=pack.cell_ids.get(refid(r.first('NAME')))
        if not file:continue
        starts=[i for i,(t,b) in enumerate(r.subs) if t in ('OBJE','MVRF')]
        for n,start in enumerate(starts):
            if r.subs[start][0]!='OBJE':continue
            end=starts[n+1] if n+1<len(starts) else len(r.subs)
            c=Cursor(r.subs[start+1:end]);obj=object_state(c);type_=r.subs[start][1].decode('ascii')
            if type_=='LEVC' and c.is_('SPAW'):
                spawn_ids.add(c.number('SPAW'));continue
            if type_ in ('NPC_','CREA') and obj['custom']:
                contents,_,_,_=inventory(c)
                if type_=='NPC_':actor=player_stats(c)
                else:
                    attrs=[c.stat() for _ in range(8)];dyn=[c.stat() for _ in range(3)]
                    actor=dict(attributes=attrs,dynamic=dyn,metadata=[],rest=c.subs[c.at:])
                acid=number(actor['rest'],'ACID',default=-1)
                if acid>=0:spawned_actors[acid]=(obj,file,type_,contents,actor)
    for r in rs:
        if r.tag!='CSTA':continue
        # CellState fog/navigation data ends at the first object marker.
        cid=refid(r.first('NAME'));file=pack.cell_ids.get(cid)
        if not file:
            if any(t=='OBJE' for t,b in r.subs):
                audit['blockers'].append('world-cell-not-converted:'+str(cid))
            continue
        if isinstance(cid,tuple) and cid[0]=='exterior':
            gx,gy=cid[1:];save.setdefault('map_cells',[]).append((gx+512)*1024+(gy+512))
            if pack.cells[file].get('name') not in ('','Wilderness'):save.setdefault('map_known',[]).append(pack.cells[file]['name'].lower())
        starts=[i for i,(t,b) in enumerate(r.subs) if t in ('OBJE','MVRF')]
        for n,start in enumerate(starts):
            end=starts[n+1] if n+1<len(starts) else len(r.subs)
            if r.subs[start][0]=='MVRF':continue
            ss=r.subs[start+1:end];c=Cursor(ss);obj=object_state(c)
            type_=r.subs[start][1].decode('ascii');counts[type_]+=1
            if not isinstance(obj['id'],str):
                missing.append(dict(cell=file,id=str(obj['id']),reason='non-string-base-id'));continue
            lua.extend(decode_lua(obj['lua'],f"object:{file}:{obj['refnum']}"))
            custom=obj['custom'];contents=[];actor=None
            if custom and type_ in ('NPC_','CREA','CONT'):
                contents,worn,mag,selected=inventory(c)
                for ii,item in enumerate(contents):lua.extend(decode_lua(item['lua'],f'contents:{file}:{obj["refnum"]}:{ii}'))
                if type_=='NPC_':actor=player_stats(c)
                elif type_=='CREA':
                    attrs=[c.stat() for _ in range(8)];dyn=[c.stat() for _ in range(3)]
                    actor=dict(attributes=attrs,dynamic=dyn,metadata=[],rest=c.subs[c.at:])
            if actor and obj['refnum'][1]<0 and number(actor['rest'],'ACID',default=-1) in spawn_ids:
                continue # attached to its persistent levelled spawn below, not duplicated as a placed actor
            mapped=links.link(obj['refnum'])
            if not mapped:
                if obj['refnum'][1]<0:
                    if type_=='LEVC':
                        spawned=spawned_actors.get(c.number('SPAW',default=-1))
                        if spawned:dynamic.append(spawned)
                        else:audit.setdefault('nativeRespawnPoints',0);audit['nativeRespawnPoints']+=1
                        continue
                    dynamic.append((obj,file,type_,contents,actor));continue
                missing.append(dict(cell=file,id=obj['id'],refnum=obj['refnum'],reason='no-unambiguous-source-placement'));continue
            origin,i,base=mapped
            if type_=='LEVC':
                spawned=spawned_actors.get(c.number('SPAW',default=-1))
                if not spawned:
                    # Empty/expired spawn: leave the existing native respawn machinery to repopulate it.
                    audit.setdefault('nativeRespawnPoints',0);audit['nativeRespawnPoints']+=1
                    continue
                spawned_obj,spawnfile,type_,contents,actor=spawned
                obj=dict(spawned_obj,refnum=obj['refnum']);file=spawnfile;custom=True
                if obj['id'] not in pack.actors:
                    missing.append(dict(cell=file,id=obj['id'],reason='spawn-actor-not-converted'));continue
            elif base['id'].lower()!=obj['id']:
                missing.append(dict(cell=file,id=obj['id'],reason='base-id-changed'));continue
            key=(origin,i)
            if key in seen:
                old=seen[key]
                if old['taken'] and obj['count']>0:
                    save['refs'].remove(old)
                elif obj['count']==0:
                    continue # original-cell removal marker; a live copy moved elsewhere wins
                else:
                    missing.append(dict(cell=file,id=obj['id'],reason='multiple-live-reference-copies'));continue
            e=dict(c=origin,i=i,id=obj['id'],enabled=obj['enabled'],taken=int(obj.get('deleted',False) or obj['count']==0),
                   lock=obj.get('lock',0),disarmed=int(bool(base.get('trap')) and not obj.get('trap')))
            if obj.get('pos'):
                pos=obj['pos'];moved=max(abs(a-b) for a,b in zip(pos[:3],base['pos']))>0.01
                if type_ in ('NPC_','CREA'):
                    e.update(pos=list(pos[:3]),yaw=pos[5])
                elif moved:e.update(opos=list(pos[:3]),orot=list(pos[3:]))
            if origin!=file:e['at']=file
            if origin!=file and type_ in ITEM_TYPES and obj['count']>0:
                # OpenMW can retain a content refnum after picking up and dropping an item.
                # Hide its baked original and recreate the portable item at the saved destination.
                dynamic.append((obj,file,type_,contents,actor));e['taken']=1;e.pop('at',None)
            if actor:
                rest=actor['rest'];flags=number(rest,'AFLG','<I')
                e.update(health=actor['dynamic'][0]['current'],fatigue=actor['dynamic'][2]['current'],
                         dead=int(bool(flags&1)),talked=int(bool(flags&16)),gold=number(rest,'GOLD'),
                         rep=number(actor['metadata'],'REPU'))
                if type_=='NPC_':e['disp']=actor['disp']
            if custom and type_ in ('NPC_','CREA','CONT'):
                e['contents']=[[it['count'],it['id'],it.get('condition',-1),it.get('soul',''),it.get('charge',-1)] for it in contents]
            save['refs'].append(e)
            seen[key]=e
            script=pack.objects.get(obj['id'],{}).get('script') or pack.actors.get(obj['id'],{}).get('script')
            if obj['locals'] and script:
                sc=pack.script(script,obj['locals'],ref=i,ref_c=origin,ref_id=obj['id'])
                if sc:save['scripts'].append(sc)
    for obj,file,type_,contents,actor in dynamic:
        if obj['count']==0 or obj.get('deleted'):continue
        pos=obj.get('pos')
        if not pos:continue
        if type_ in ITEM_TYPES and obj['id'] in pack.objects:
            entry=dict(id=obj['id'],n=abs(obj['count']),c=file,pos=list(pos[:3]),yaw=pos[5])
            for src,dst in [('condition','cond'),('soul','soul'),('charge','charge')]:
                if src in obj:entry[dst]=obj[src]
            save.setdefault('dropped',[]).append(entry)
        elif type_ in ('NPC_','CREA') and obj['id'] in pack.actors:
            flags=number(actor['rest'],'AFLG','<I') if actor else 0
            save.setdefault('placed',[]).append(dict(id=obj['id'],c=file,pos=list(pos[:3]),yaw=pos[5],
                                                     health=actor['dynamic'][0]['current'] if actor else 1,dead=int(bool(flags&1))))
        else:
            definition=next((r for r in rs if r.tag=='MISC' and refid(r.first('NAME'))==obj['id']),None)
            if definition and text(definition.first('FNAM',b''))=='Debris' and number(definition.subs,'MCDT','<fii')==(0.0,0,0):
                audit.setdefault('cosmeticDebrisOmitted',0);audit['cosmeticDebrisOmitted']+=1
            else:missing.append(dict(cell=file,id=obj['id'],reason='unsupported-dynamic-reference'))
    audit['worldObjectsByType']=dict(counts);audit['unmappedReferences']=missing
    # Reference loss is visible and gates installation, even when a partial conversion is useful for debugging.
    if missing:audit['blockers'].append(f'unmapped-world-references:{len(missing)}')


def lua_audit(pack,masters,lua,audit):
    equivalents={
        'perfectionist.omwscripts':('native state imported','Level baseline imported; existing native level/history UI handles future gains.'),
        'completionist.omwscripts':('native state imported','Manual checklist imported; journal/quest completion is handled natively.'),
        'hudmarkers.omwscripts':('native replacement','Native marker HUD; original Lua widget state is not run.'),
        'quest_markers_plus.omwscripts':('native replacement','Native quest targets/compass; selected Lua target and custom hints need separate mapping.'),
        'simple-exit-detector.omwscripts':('native replacement','Converted exit routes and native exit picker.'),
        'vov openmw.omwscripts':('native replacement','Native dialogue/voice playback; voice cache is not persistent game progress.'),
        'impact effects.omwscripts':('native replacement','Native converted impact effects; particles restart.'),
        'luaphysicsengine.omwscripts':('partial native replacement','Native loose-item physics exists. Saved destructible/container instance state requires review.'),
        'advanced world map.omwscripts':('partial native replacement','Native map/visited cells; OpenMW UI layout is not imported.'),
        'advanced world map - tracking.omwscripts':('partial native replacement','Native location/quest tracking; Lua location lists retained in sidecar.'),
        'proximitytool.omwscripts':('partial native replacement','Native nearby locations and markers; Lua local marker state retained in sidecar.'),
        'zmodutils.omwscripts':('Lua support library','Sources staged; full OpenMW API is not guaranteed.'),
        'openmw_luahelper.omwscripts':('partial native replacement','Existing native integrations cover selected functions; arbitrary callbacks are not run.'),
        'builtin.omwscripts':('engine replacement','3DS native controls/mechanics replace OpenMW built-in controllers.'),
    }
    deps=[]
    for name in masters:
        if not name.lower().endswith('.omwscripts'):continue
        status,note=equivalents.get(name.lower(),('unmapped Lua dependency','No reviewed native/state adapter.'))
        deps.append(dict(name=name,status=status,note=note,sourceStaged=name.lower() in pack.mods))
    audit['luaDependencies']=deps
    audit['luaStatefulScripts']=[dict(path=s['path'],scope=s['scope'],bytes=s['bytes'],decodeError=s['decodeError'],timers=s['timers']) for s in lua if s['bytes'] or s['timers']]
    audit['warnings']+=['OpenMW Lua scripts are never executed by the importer. Remaining states are preserved in the sidecar, not declared compatible.',
                       'OpenMW map-fog textures, script timers, AI package stacks and queued projectiles/events need separate adapters.',
                       'NPC/creature base-record edits, actor skill/attribute deltas, faction-reaction overrides and weather transitions are not fully mapped; native pack definitions/mechanics apply.',
                       'Native equipment/ability formulas recalculate derived maxima and skill caps; these can differ from OpenMW even when base stats and inventory match.']


def supplement_record(id_,rec,pack):
    """Import exact non-scripted item stats; share a same-type/subtype native model."""
    if rec is None or rec.first('SCRI') or rec.first('ENAM'):return None
    values=dict(id=id_,name=text(rec.first('FNAM',id_.encode())),quality=0,uses=0)
    if rec.tag in ('PROB','LOCK','REPA'):
        if rec.tag=='REPA':weight,value,uses,quality=unpack('<fiif',rec.first('RIDT'))
        else:weight,value,quality,uses=unpack('<fifi',rec.first('PBDT' if rec.tag=='PROB' else 'LKDT'))
        values.update(weight=weight,value=value,quality=quality,uses=uses)
    elif rec.tag=='WEAP':
        weight,value,subtype,health,speed,reach,enchant,*damage_flags=unpack('<fiHHffH6BI',rec.first('WPDT'))
        values.update(weight=weight,value=value,subtype=subtype,health=health,speed=speed,reach=reach,enchant=enchant,
                      damage=list(damage_flags[:6]),flags=damage_flags[6])
    elif rec.tag=='CLOT':
        subtype,weight,value,enchant=unpack('<ifHH',rec.first('CTDT'))
        values.update(weight=weight,value=value,subtype=subtype,health=0,speed=1,reach=1,enchant=enchant,damage=[0]*6,flags=0)
    else:return None
    bases=[o for o in pack.objects.values() if o.get('type')==rec.tag
           and ('subtype' not in values or o.get('wtype' if rec.tag=='WEAP' else 'ctype')==values['subtype'])]
    if not bases:return None
    base=min(bases,key=lambda o:(abs(o.get('quality',0)-values['quality']),o['id']))
    if rec.tag=='CLOT':values['flags']=base.get('flags',0)
    return dict(base=base['id'].lower(),**values)


def convert(source,data,source_dirs):
    rs=list(records(source));head=rs[0]
    if head.tag!='TES3' or head.first('FORM') is None:raise FormatError('Expected an OpenMW save with FORM header')
    version=unpack('<I',head.first('FORM'))
    if not 27<=version<=34:raise FormatError(f'OpenMW FORM {version} unsupported; supported range 27..34')
    if sum(r.tag=='PLAY' for r in rs)!=1:raise FormatError('Expected one player record')
    pack=Pack(data);masters=[text(b) for b in head.all('MAST')]
    audit=dict(formatVersion=version,masters=masters,warnings=[],blockers=[],missingItems=[],missingSpells=[])
    audit_content(pack,masters,audit)
    save,lua=convert_player(rs,pack,version,audit)
    dynamic_content(rs,pack,save,audit)
    # Complete journal text is taken from the save, including mod-added entries.
    for r in rs:
        if r.tag=='QUES':
            q=refid(r.first('YETO'));save['journal_index'][q]=number(r.subs,'QSTA')
            if number(r.subs,'QFIN','<b'):save['quests_finished'].append(q)
        elif r.tag=='JOUR' and number(r.subs,'JETY')==0:
            q=refid(r.first('YETO'));info=refid(r.first('YEIN'));txt=text(r.first('TEXT',b''))
            # Use authored index where unambiguous; preserve unknown text without guessing a stage.
            entries=pack.journal.get(q,{}).get('entries',[])
            matches=[e['index'] for e in entries if e.get('text')==txt]
            save['journal'].append(dict(quest=q,index=matches[0] if len(set(matches))==1 else 0,text=txt))
        elif r.tag=='JOUR' and number(r.subs,'JETY')==1:
            save.setdefault('topic_log',{}).setdefault(refid(r.first('YETO')),[]).append(text(r.first('TEXT',b'')))
        elif r.tag=='GLOB':save['globals'][refid(r.first('NAME'))]=number(r.subs,'FLTV','<f')
        elif r.tag=='DIAS':save['topics']=[refid(b) for b in r.all('TOPI')]
        elif r.tag=='GSCR':
            name=refid(r.first('NAME'));c=Cursor(r.subs[1:]);values=c.locals();sc=pack.script(name,values)
            if sc:sc['running']=number(r.subs,'RUN_');save['scripts'].append(sc)
            else:audit['warnings'].append('Global script absent from pack: '+name)
        elif r.tag=='DCOU':
            counts={};id_=None
            for t,b in r.subs:
                if t=='ID__':id_=refid(b)
                elif t=='COUN' and id_:counts[id_]=unpack('<i',b)
            save['dead_counts']=counts
        elif r.tag=='STLN':
            item=None;owner=None
            for t,b in r.subs:
                if t=='NAME':item=refid(b)
                elif t in ('ONAM','FNAM'):owner=refid(b)
                elif t=='COUN' and item and owner:
                    save.setdefault('stolen_from',{}).setdefault(item,[]).append(owner)
                    save.setdefault('stolen',{}).setdefault(item,0);save['stolen'][item]+=unpack('<i',b)
        elif r.tag=='LUAM':
            c=Cursor(r.subs);c.take('LUAW');c.take('FRMR');lua+=decode_lua(c.lua(),'global')
    save['hour']=save['globals'].get('dayspassed',0)*24+save['globals'].get('gamehour',9)
    # Keep the NPC respawn clock in the native calendar's hours, not elapsed frame seconds.
    for r in rs:
        if r.tag=='CSTA' and r.first('RESP') is not None:
            file=pack.cell_ids.get(refid(r.first('NAME')))
            if file:
                hour,day=unpack('<fi',r.first('RESP'));save.setdefault('cell_respawn',{})[file]=day*24+hour
    save['corprus_since']=-2 if 'corprus immunity' in save['stats']['spells'] else save['corprus_since']
    links=ReferenceMap(pack,masters,source_dirs,audit)
    convert_world(rs,pack,links,save,audit,lua)
    # Supplement an unused tool that was absent from the converted world, using
    # existing tool artwork but the exact source quality, uses, value and weight.
    supplements=[]
    needed={i['id'] for i in save['inventory']}
    needed.update(row[1] for ref in save['refs'] for row in ref.get('contents',[]) if row[0])
    for id_ in sorted(needed-pack.objects.keys()):
        rec=links.raw_records.get(id_)
        supplement=supplement_record(id_,rec,pack)
        if supplement:
            supplements.append(supplement);pack.objects[id_]=dict(pack.objects[supplement['base']],**supplement)
    if supplements:
        save['imported_objects']=supplements;audit['supplementedObjects']=supplements
        audit['warnings'].append('Imported unused items keep source stats; existing same-type/subtype items supply their icons/models.')
        if len(supplements)>64:audit['blockers'].append('too-many-supplemental-records')
    # Global script target contexts must survive, otherwise actor commands may hit the player.
    byname={s['name'].lower():s for s in save['scripts'] if not s.get('item') and 'ref_c' not in s}
    for r in rs:
        if r.tag=='GSCR' and r.first('TARG') is not None:
            sc=byname.get(refid(r.first('NAME')));rn=r.first('FRMR')
            target=links.link(unpack('<Ii',rn)) if rn else None
            if sc and target:sc['tgt_c'],sc['tgt_i']=target[:2]
            elif sc:sc['running']=0;audit['warnings'].append('Suspended unmapped target script: '+sc['name'])
    audit['missingItems']=sorted({i['id'] for i in save['inventory'] if i['id'] not in pack.objects})
    audit['missingSpells']=sorted({i for i in save['stats']['spells'] if i not in pack.spells})
    contents={row[1] for ref in save['refs'] for row in ref.get('contents',[]) if row[0]}
    audit['missingContainerItems']=sorted(contents-pack.objects.keys()-pack.actors.keys())
    if audit['missingItems']:audit['blockers'].append('missing-inventory-records')
    if audit['missingSpells']:audit['blockers'].append('missing-player-spells')
    if audit['missingContainerItems']:audit['blockers'].append('missing-container-records')
    lua_audit(pack,masters,lua,audit)
    audit['recordCounts']=dict(collections.Counter(r.tag for r in rs))
    audit['converted']=dict(inventory=len(save['inventory']),journal=len(save['journal']),quests=len(save['journal_index']),
                           references=len(save['refs']),scripts=len(save['scripts']))
    audit['conversionReady']=not audit['blockers']
    audit['validation']=dict(staticConversion=not audit['blockers'],nativeRoundtrip=False,armRoundtrip=False,hardware=False)
    audit['readyForInstallation']=False # Only an independent engine validation can authorize staging.
    compact_cells(save)
    return save,audit,lua


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('save',type=Path);p.add_argument('--data',type=Path,required=True)
    p.add_argument('--source-dir',type=Path,action='append',default=[]);p.add_argument('--out',type=Path,required=True)
    args=p.parse_args()
    if args.out.exists():p.error('Output folder already exists; choose a new folder to protect previous results')
    save,audit,lua=convert(args.save,args.data,args.source_dir)
    args.out.mkdir(parents=True,exist_ok=False)
    source=args.out/'source.omwsave';shutil.copy2(args.save,source)
    original=hashlib.sha256(args.save.read_bytes()).hexdigest()
    if hashlib.sha256(source.read_bytes()).hexdigest()!=original:raise FormatError('Source copy hash mismatch')
    audit.update(sourceSha256=original,sourceBytes=args.save.stat().st_size,sourceUnchanged=True)
    savepath=args.out/f'3ds/mw3ds/saves/openmw_{original[:12]}.json';savepath.parent.mkdir(parents=True)
    raw=json.dumps(save,ensure_ascii=False,separators=(',',':'),allow_nan=False).encode('utf-8')
    savepath.write_bytes(b'MWZ1'+struct.pack('<I',len(raw))+zlib.compress(raw,6))
    audit['convertedSave']=dict(relativePath=savepath.relative_to(args.out).as_posix(),sha256=hashlib.sha256(savepath.read_bytes()).hexdigest(),bytes=savepath.stat().st_size)
    title=save['stats']['name'].replace('\t',' ').replace('\n',' ')
    place=save['cell'];timestamp=2208988800000+int(time.time()*1000)
    savepath.with_suffix('.json.meta').write_text(f'{title}\t{place}\t{save["stats"]["level"]}\t{timestamp}\t1\n',encoding='utf-8')
    save_json(args.out/'audit.json',audit);save_json(args.out/'lua-state-sidecar.json',lua)
    save_json(args.out/'expected-player.json',audit['sourcePlayer'])
    save_json(args.out/'converted-inspection.json',save)
    print(json.dumps(dict(output=str(args.out),conversionReady=audit['conversionReady'],converted=audit['converted'],
                          blockers=audit['blockers'],missingItems=audit['missingItems'],missingSpells=audit['missingSpells'])))
    return 0 if audit['conversionReady'] else 2


if __name__=='__main__':raise SystemExit(main())
