"""Reachable actor assets, fallback dependencies and real native library reloads."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import struct
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from actor_media import build_actor_media
from actors import mat34, write_actor_library, write_skeletons
from mwfiles import Archives
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / 'build/native/mw3ds-native.exe'


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-actor-media-') as temp:
        root = Path(temp)
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        for path in paths: path.mkdir()
        layers(root, paths, [
            {'meshes/npc.nif': b'base'},
            {'meshes/npc.nif': b'a', 'meshes/female.nif': b'female'},
            {'meshes/npc.nif': b'b'},
            {'meshes/shield.nif': b'shield'}])
        archive = Archives(data_files=paths[0], overlays=paths[1:])
        assert archive.owned_names('.nif') == {'meshes\\npc.nif','meshes\\female.nif','meshes\\shield.nif'}
        out = root / 'pack'
        (out / 'cells').mkdir(parents=True)
        skeletons = {}
        def convert(version, choices, key):
            selected = archive.with_versions(choices)
            with selected.capture_dependencies() as deps:
                source = selected.read('meshes/female.nif') if selected.exists('meshes/female.nif') else selected.read('meshes/npc.nif')
                shield = selected.exists('meshes/shield.nif')
                if shield: selected.read('meshes/shield.nif')
            value = {b'base': 1, b'a': 2, b'b': 3, b'female': 9}[source]
            skeleton_key = (source, version)
            if skeleton_key not in skeletons:
                slot = len(skeletons); skeletons[skeleton_key] = slot
                bones = [{'name': 'root bone' if i == 0 else 'part_' + str(i), 'parent': -1,
                          'rest': mat34(np.identity(4))} for i in range(value)]
                write_skeletons(out / 'cells' / f'skel_{slot}.skl', [{'bones':bones,'tracks':[],'groups':[]}])
            slot = skeletons[skeleton_key]
            library = f'cells/actors/00/{key or "npc_" + str(version)}.aml'
            file = out / library; file.parent.mkdir(parents=True,exist_ok=True)
            x = value + 10 * version
            mesh = {'pos': np.array([[x,0,0],[x+1,0,0],[x,0,1]],dtype=float),
                    'uv': np.zeros((3,2)), 'colors': np.full((3,4),255,dtype=np.uint8),
                    'tris': np.array([0,1,2]), 'flags':0, 'alpha_ref':0, 'kind':0, 'bone':0}
            meshes = [mesh] * (1 + version + shield)
            write_actor_library(file,meshes,[''] * len(meshes))
            return {'lib':library,'skel':slot,'scale':[1.1 + version * .1]*2 + [1.3 + version * .1]}, deps
        baseline = [convert(version, {}, None) for version in range(2)]
        rows = [build_actor_media(archive,'npc',version,
                lambda choices,key,version=version: convert(version,choices,key) if choices else baseline[version])
                for version in range(2)]
        assert all(len(row['assets']) == 3 and len(row['profiles']) == 4 for row in rows), rows
        game = {'cell':'Test','chargen':False,'actors':[{'id':'npc','name':'latest','media_version':1,**baseline[1][0]}],
                'actor_variants':[{'id':'npc','versions':[{'source':'','actor':{'id':'npc','name':'base','media_version':0,**baseline[0][0]}},
                                                       {'source':'c','actor':{'id':'npc','name':'latest','media_version':1,**baseline[1][0]}}]}]}
        # Actor definitions use skel/lib; scale belongs only to the media profile.
        (out / 'game.json').write_text(json.dumps(game))
        (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':rows}))
        env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(out)
        for mask in range(8):
            disabled = {name for bit,name in enumerate(('a','b','c')) if mask & (1 << bit)}
            env['MW3DS_DISABLED_ESP_IDS'] = ','.join(sorted(disabled))
            result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
            assert result.returncode == 0, result.stdout + result.stderr
            lines = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t')]
            assert len(lines) == 3 and lines[0][2:] == lines[2][2:], lines
            selected = Archives(data_files=paths[0],overlays=paths[1:],disabled_sources=disabled)
            source = selected.read('meshes/female.nif') if selected.exists('meshes/female.nif') else selected.read('meshes/npc.nif')
            value = {b'base':1,b'a':2,b'b':3,b'female':9}[source]
            version = int('c' not in disabled); shield = selected.exists('meshes/shield.nif')
            chosen = lines[1]
            assert int(chosen[6]) == version and int(chosen[7]) == 3 * (1 + version + shield), lines
            assert int(chosen[8]) == value and float(chosen[11]) == value + 10 * version, lines
            assert abs(float(chosen[9]) - 1.25 * (1.1 + version * .1)) < .0001, lines
            assert abs(float(chosen[10]) - 1.25 * (1.3 + version * .1)) < .0001, lines
        env['MW3DS_DISABLED_ESP_IDS'] = ''
        original_actor = game['actor_variants'][0]['versions'][0]['actor']
        game['actor_variants'][0]['versions'][0]['actor'] = None
        (out / 'game.json').write_text(json.dumps(game)); env['MW3DS_DISABLED_ESP_IDS'] = 'c'
        result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
        assert result.returncode == 0,result.stdout + result.stderr
        hidden = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t1\t')][0]
        assert int(hidden[7]) == 0 and float(hidden[13]) == 0,hidden
        game['actor_variants'][0]['versions'][0]['actor'] = original_actor
        (out / 'game.json').write_text(json.dumps(game)); env['MW3DS_DISABLED_ESP_IDS'] = ''
        def fails():
            result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
            assert result.returncode == 2, result.stdout + result.stderr
        profile = rows[1]['profiles'][0]
        good = profile['lib']; profile['lib'] = '../escape.aml'
        (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':rows})); fails()
        profile['lib'] = good
        (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':rows}))
        file = out / good; data = file.read_bytes(); file.unlink(); fails()
        file.write_bytes(b'BAD!' + data[4:]); fails(); file.write_bytes(data)
        profile['scale'][0] = 0
        (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':rows})); fails()
        assert archive._dependency_scopes == []
    print('actor media: 8 record/asset combinations, fallback discovery, shared ownership, real libraries/skeletons, placement scale, three reloads and invalid selections PASS')


def real_check():
    """Read installed meshes without changing game data, and exercise Converter itself."""
    import convert_cell
    import textures
    from mwfiles import Record
    original = Archives()
    models = ['meshes/r/guar.nif', 'meshes/r/packrat.nif', 'meshes/r/rust rat.nif']
    data = [original.read(path) for path in models]
    with tempfile.TemporaryDirectory(prefix='mw3ds-real-actor-media-') as temp:
        root = Path(temp).resolve()
        paths = [root / name for name in ('Data Files','a','b','shared')]
        for path in paths: path.mkdir()
        alias = 'meshes/test_actor.nif'
        layers(root,paths,[{alias:data[0]},{alias:data[1]},{alias:data[2]},{}])
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas],data_files=paths[0],overlays=paths[1:])
        record = Record('CREA',0,[('NAME',b'fixture_creature\0'),('MODL',b'test_actor.nif\0'),
                                  ('FLAG',struct.pack('<i',0)),('XSCL',struct.pack('<f',1.2))])
        db = {'objects':{record.id:record},'RACE':{},'LEVI':{},'LEVC':{},'SCPT':{},'DIAL':{},'dialogue':[]}
        out = root / 'pack'; (out / 'cells').mkdir(parents=True)
        with patch.object(convert_cell,'OUT',out),patch.object(textures,'OUT',out):
            converter = convert_cell.Converter(db,archive,textures.TextureSet(archive,128))
            assert 'meshes\\test_actor.nif' in converter.actor_nif_candidates(record)
            row = build_actor_media(archive,record.id,0,
                lambda choices,key:converter.convert_actor_media(record,choices,key))
            assert len(row['profiles']) == 3 and len(converter.skel_index) == 1
            for index,skeleton in enumerate(converter.skeletons):
                write_skeletons(out / 'cells' / f'skel_{index}.skl',[skeleton])
            baseline = converter.convert_actor_media(record,{},None)[0]
            (out / 'game.json').write_text(json.dumps({'cell':'Test','chargen':False,
                'actors':[{'id':record.id,'name':'real creature','media_version':0,**baseline}]}))
            (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':[row]}))
            env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(out)
            counts = set()
            for mask in range(4):
                disabled = {name for bit,name in enumerate(('a','b')) if mask & (1<<bit)}
                env['MW3DS_DISABLED_ESP_IDS'] = ','.join(sorted(disabled))
                result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
                assert result.returncode == 0,result.stdout + result.stderr
                lines = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t')]
                assert len(lines) == 3 and lines[0][2:] == lines[2][2:],lines
                selected = archive.with_disabled(disabled)
                version = next(i for i,v in enumerate(archive.versions(alias)) if v == selected.selected(alias))
                profile = next(p for p in row['profiles'] if list(p['versions']) == [version])
                assert lines[1][3] == profile['lib'] and int(lines[1][4]) == profile['skel'],lines
                assert abs(float(lines[1][9]) - 1.5) < .0001 and abs(float(lines[1][10]) - 1.5) < .0001,lines
                counts.add((int(lines[1][7]),int(lines[1][8])))
            assert len(counts) == 3,counts
            converter.save_cache()
            again = convert_cell.Converter(db,archive,textures.TextureSet(archive,128))
            assert again.skel_index == converter.skel_index and len(again.skeletons) == 1
            saved = archive.read(alias)
            paths[2].joinpath('meshes/test_actor.nif').write_bytes(b'corrupt')
            try:
                converter.convert_actor_media(record,{},None)
            except (ValueError,struct.error,IndexError):
                pass
            else: raise AssertionError('Corrupt source-owned actor NIF was accepted')
            assert converter.npcs.arch is archive and converter.media_context is None and archive._dependency_scopes == []
            paths[2].joinpath('meshes/test_actor.nif').write_bytes(saved)
            assert converter.convert_actor_media(record,{},None)[0] == baseline
            # A source-only model can vanish while its logical creature record
            # remains active. Remove its rendered mesh and preserve vanilla's
            # generic actor collision cylinder.
            paths[0].joinpath(alias).unlink()
            additive_archive = Archives(bsa_names=[bsa.path for bsa in original.bsas],data_files=paths[0],overlays=paths[1:])
            additive = convert_cell.Converter(db,additive_archive,textures.TextureSet(additive_archive,128))
            additive_row = build_actor_media(additive_archive,record.id,0,
                lambda choices,key:additive.convert_actor_media(record,choices,key))
            absent = next(p for p in additive_row['profiles'] if tuple(p['versions']) == (-1,))
            assert absent['lib'] == '' and absent['skel'] == -1,absent
            for index,skeleton in enumerate(additive.skeletons):
                write_skeletons(out / 'cells' / f'skel_{index}.skl',[skeleton])
            (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':[additive_row]}))
            env['MW3DS_DISABLED_ESP_IDS'] = 'a,b'
            result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
            assert result.returncode == 0,result.stdout + result.stderr
            hidden = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t1\t')][0]
            assert int(hidden[7]) == 0 and float(hidden[13]) == 28,hidden
            print('real creature assets: installed guar / packrat / rust rat libraries and skeletons, 4 source combinations, scale, exact restoration and registry isolation PASS',sorted(counts))


def npc_check():
    import hashlib
    import convert_cell
    import textures
    from animlayers import npc_skeletons
    from mwfiles import Record, load_db
    db = load_db(); original = Archives()
    npc = db['objects']['ranis athrys']
    head = db['objects'][npc.zstr('BNAM').lower()]
    other_head = next(r for r in db['objects'].values() if r.tag == 'BODY' and r.get('BYDT')
                     and r.get('BYDT')[0] == 0 and r.zstr('MODL') and r.id != head.id
                     and original.exists('meshes/' + r.zstr('MODL')))
    record = Record(npc.tag,npc.flags,[(tag,b'fixture_npc\0' if tag == 'NAME' else
                    b'fixture_head\0' if tag == 'BNAM' else data) for tag,data in npc.subs])
    body = Record(head.tag,head.flags,[(tag,b'fixture_head\0' if tag == 'NAME' else
                    b'test_head.nif\0' if tag == 'MODL' else data) for tag,data in head.subs])
    db['objects'][record.id] = record; db['objects'][body.id] = body
    with tempfile.TemporaryDirectory(prefix='mw3ds-real-npc-media-') as temp:
        root = Path(temp).resolve()
        paths = [root / name for name in ('Data Files','a','b','shared')]
        for path in paths: path.mkdir()
        layers(root,paths,[{'meshes/test_head.nif':original.read('meshes/' + head.zstr('MODL'))},
                           {'meshes/base_anim_female.nif':original.read('meshes/base_anim.nif')},
                           {'meshes/test_head.nif':original.read('meshes/' + other_head.zstr('MODL'))},{}])
        archive = Archives(bsa_names=[bsa.path for bsa in original.bsas],data_files=paths[0],overlays=paths[1:])
        out = root / 'pack'; (out / 'cells').mkdir(parents=True)
        with patch.object(convert_cell,'OUT',out),patch.object(textures,'OUT',out):
            converter = convert_cell.Converter(db,archive,textures.TextureSet(archive,128))
            assert {'meshes\\test_head.nif','meshes\\base_anim_female.nif'} <= converter.actor_nif_candidates(record)
            row = build_actor_media(archive,record.id,0,
                lambda choices,key:converter.convert_actor_media(record,choices,key))
            assert len(row['profiles']) == 4 and len(row['assets']) == 2,row
            npc_skeletons(converter)
            for index,skeleton in enumerate(converter.skeletons):
                names = {group['name'] for group in skeleton['groups']}
                assert {'Idle','RunForward','Attack1h','Death1'} <= names,names
                write_skeletons(out / 'cells' / f'skel_{index}.skl',[skeleton])
            baseline = converter.convert_actor_media(record,{},None)[0]
            (out / 'game.json').write_text(json.dumps({'cell':'Test','chargen':False,
                'actors':[{'id':record.id,'name':'real NPC','media_version':0,**baseline}]}))
            (out / 'game_actor_media.json').write_text(json.dumps({'actor_media':[row]}))
            env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(out)
            libraries, rigs = set(),set()
            for mask in range(4):
                disabled = {name for bit,name in enumerate(('a','b')) if mask & (1<<bit)}
                env['MW3DS_DISABLED_ESP_IDS'] = ','.join(sorted(disabled))
                result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=30)
                assert result.returncode == 0,result.stdout + result.stderr
                lines = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t')]
                assert len(lines) == 3 and lines[0][2:] == lines[2][2:],lines
                versions = [next((i for i in range(len(asset['versions'])-1,-1,-1)
                            if any(not source or source not in disabled for source in asset['versions'][i]['sources'])), -1)
                            for asset in row['assets']]
                profile = next(p for p in row['profiles'] if list(p['versions']) == versions)
                assert lines[1][3] == profile['lib'] and int(lines[1][4]) == profile['skel'],lines
                assert int(lines[1][7]) > 1000 and int(lines[1][12]) > 20,lines
                assert abs(float(lines[1][9]) - profile['scale'][0] * 1.25) < .0001,lines
                libraries.add(hashlib.sha256((out / profile['lib']).read_bytes()).digest())
                rigs.add(hashlib.sha256((out / 'cells' / f'skel_{profile["skel"]}.skl').read_bytes()).digest())
            assert len(libraries) >= 2 and len(rigs) >= 2,(len(libraries),len(rigs))
            assert converter.npcs.arch is archive and converter.media_context is None
    print('real NPC assets: independent head mesh and female/base animation sources, complete layered animation groups, four native choices and exact reload restoration PASS')


def pack_check(path):
    """The private Balmora integration fixture uses these two known ESP owners."""
    owners = ('esp_a1x_balmorastoragehome_c4d4235f','esp_bcsounds_221fa6b3')
    env = os.environ.copy(); env['MW3DS_ACTOR_MEDIA_FIXTURE'] = str(Path(path).resolve())
    env.pop('MW3DS_ACTOR_MEDIA_WORLD_CELL',None)
    env['MW3DS_ACTOR_MEDIA_IDS'] = 'guar,ranis athrys'
    outcomes = []
    for mask in range(4):
        env['MW3DS_DISABLED_ESP_IDS'] = ','.join(name for bit,name in enumerate(owners) if mask & (1<<bit))
        result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=60)
        assert result.returncode == 0,result.stdout + result.stderr
        rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORMEDIA\t')]
        assert len(rows) == 6,rows
        first = {row[2]:row[3:] for row in rows if row[1] == '0'}
        chosen = {row[2]:row[3:] for row in rows if row[1] == '1'}
        restored = {row[2]:row[3:] for row in rows if row[1] == '2'}
        assert first == restored and all(float(row[-1]) == 28 for row in chosen.values()),rows
        outcomes.append(chosen)
    assert outcomes[0]['guar'] == outcomes[1]['guar'] and outcomes[0]['ranis athrys'] != outcomes[1]['ranis athrys']
    assert outcomes[0]['ranis athrys'] == outcomes[2]['ranis athrys'] and outcomes[0]['guar'] != outcomes[2]['guar']
    assert outcomes[1]['ranis athrys'] == outcomes[3]['ranis athrys'] and outcomes[2]['guar'] == outcomes[3]['guar']
    if '--placed' in sys.argv:
        env['MW3DS_ACTOR_MEDIA_WORLD_CELL'] = 'Balmora, Guild of Mages'
        for mask in range(4):
            env['MW3DS_DISABLED_ESP_IDS'] = ','.join(name for bit,name in enumerate(owners) if mask & (1<<bit))
            result = subprocess.run([EXE],cwd=ROOT,env=env,capture_output=True,text=True,timeout=60)
            assert result.returncode == 0,result.stdout + result.stderr
            rows = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('ACTORPLACED\t')]
            assert len(rows) == 3 and rows[0][2:] == rows[2][2:],rows
            assert rows[0][6:8] == rows[1][6:8] == ['1','1'],rows
            assert rows[0][8:] == rows[1][8:] and rows[1][-1] == '0',rows # scale, tint, idles, no retained hidden meshes
            assert (rows[0][2] != rows[1][2]) == bool(mask & 1),rows
        print('placed NPC: actual world/cell loading, one rendered actor and collision cylinder, preserved lighting/idles/scale, released inactive buffers and exact restoration PASS')
    print('private 17-ESP pack: four independent NPC/creature asset choices, real native libraries and animation skeletons, preserved scale/collision and exact three-reload restoration PASS')


if __name__ == '__main__':
    main()
    if '--real' in sys.argv:
        real_check()
        npc_check()
    if '--pack' in sys.argv: pack_check(sys.argv[sys.argv.index('--pack') + 1])
