"""Build an isolated guidebook test title without changing the working build.

Requires devkitARM, an existing ARM LuaJIT library and the owner's local artwork.
No game data is embedded. The audited documentation pack can be bundled for
one-file deployment through RemotePilot's verified CIA updater.
"""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import argparse, hashlib, importlib.util, json, os, shutil, struct, subprocess

ROOT=Path(__file__).resolve().parents[2]
OLD='sdmc:/3ds/mw3ds'
TITLE_ID='000400000F3D5B00'
RESERVED_IDS={'000400000F3D5000','000400000F3D5100','000400000F3D5200','000400000F3D5300'}

def main(args):
    isMain=args.target=='main'
    titleId='000400000F3D5000' if isMain else TITLE_ID
    storage='sdmc:/3ds/mw3ds' if isMain else 'sdmc:/3ds/chaotic-mw3ds-nov12'
    homeName='MW3DS' if isMain else 'Chaotic MW3DS Nov Test'
    receiptName='guidebook-main-package.json' if isMain else 'guidebook-package.json'
    assert isMain or titleId not in RESERVED_IDS, 'Guidebook preview must not replace Latest, Test or the updater companion'
    if isMain and not args.main_icon:raise ValueError('Main-title update requires the existing main icon to preserve HOME presentation')
    out=ROOT/'build';stage=out/'guidebook-preview';build=stage/'build';build.mkdir(parents=True,exist_ok=True)
    sourceHashes={}
    for folder in ('source','include'):
        (stage/folder).mkdir(exist_ok=True)
        for src in (ROOT/folder).iterdir():
            if not src.is_file():continue
            content=src.read_text(encoding='utf-8-sig')
            sourceHashes[src.relative_to(ROOT).as_posix()]=hashlib.sha256(content.replace('\r\n','\n').encode()).hexdigest()
            (stage/folder/src.name).write_text(content.replace(OLD,storage).replace(storage+"/data",OLD+"/data").replace(storage+"/guidebook",OLD+"/guidebook"),encoding='utf-8',newline='\n')
    previousPath=out/receiptName
    previous=json.loads(previousPath.read_text(encoding='utf-8')) if previousPath.exists() else {}
    unchanged=(previous.get('sourceFiles')==sourceHashes and previous.get('titleId')==titleId
               and previous.get('embedsGuidebookData',False)==args.embed_guidebook)
    titleVersion=args.title_version or (previous.get('titleVersion',0)+(0 if unchanged else 1))
    titleVersion=max(1,titleVersion)
    if not 1<=titleVersion<=65535:raise ValueError('Title version out of range')
    dkp=args.devkitpro.resolve();lua=args.luajit.resolve();private=args.artwork_root.resolve()
    for path in (lua/'libluajit.a',lua/'lua.h',private/'build/banner-goty.bnr',private/'assets/mw3ds-home-icon-48.png'):
        if not path.is_file():raise FileNotFoundError(path)
    log=[]
    def run(cmd):
        result=subprocess.run([str(v) for v in cmd],cwd=stage,capture_output=True,text=True)
        if result.returncode:raise RuntimeError(' '.join(map(str,cmd))+'\n'+result.stdout+result.stderr)
        return result.stdout+result.stderr
    gcc=dkp/'devkitARM/bin/arm-none-eabi-gcc.exe';gxx=dkp/'devkitARM/bin/arm-none-eabi-g++.exe'
    arch=['-march=armv6k','-mtune=mpcore','-mfloat-abi=hard','-mtp=soft']
    flags=['-g','-Wall','-O2','-mword-relocations','-ffunction-sections','-D__3DS__',*arch]
    for inc in (stage/'include',lua,dkp/'libctru/include',dkp/'portlibs/3ds/include',build):flags+=['-I',str(inc)]
    run([dkp/'tools/bin/picasso.exe','-o',build/'cell.shbin',stage/'source/cell.v.pica'])
    blob=build/'cell.shbin'
    (build/'cell_shbin.h').write_text('#pragma once\n#include <stddef.h>\n#include <stdint.h>\nextern const uint8_t cell_shbin[],cell_shbin_end[];\nstatic constexpr size_t cell_shbin_size='+str(blob.stat().st_size)+';\n')
    (build/'cell.shbin.s').write_text('.section .rodata\n.balign 4\n.global cell_shbin\n.global cell_shbin_end\ncell_shbin:\n.incbin "'+blob.as_posix()+'"\ncell_shbin_end:\n')
    def compile(src):
        obj=build/(src.stem+'.o');cxx=src.suffix=='.cpp'
        diagnostics=run([gxx if cxx else gcc,*flags,*(['-fno-rtti','-fno-exceptions','-std=gnu++20'] if cxx else []),'-c',src,'-o',obj])
        print('ARM '+src.name,flush=True);return obj,diagnostics
    sources=sorted((stage/'source').glob('*.cpp'))+sorted((stage/'source').glob('*.c'))
    with ThreadPoolExecutor(max_workers=4) as pool:results=list(pool.map(compile,sources))
    (build/'compile.log').write_text('\n'.join(result[1] for result in results),encoding='utf-8')
    run([gcc,*arch,'-c',build/'cell.shbin.s','-o',build/'cell.shbin.o'])
    elf=stage/'mw3ds.elf'
    run([gxx,'-specs=3dsx.specs','-g',*arch,'-Wl,-Map,'+str(build/'mw3ds.map'),'-Wl,--wrap=linearAlloc,--wrap=linearMemAlign,--wrap=linearFree','-o',elf,build/'cell.shbin.o',*[r[0] for r in results],'-L'+str(dkp/'libctru/lib'),'-L'+str(dkp/'portlibs/3ds/lib'),'-lcitro2d','-lcitro3d','-lctru',lua/'libluajit.a','-lz','-lm'])
    binary=elf.read_bytes()
    assert storage.encode() in binary
    assert isMain or (storage+'/save.json').encode() in binary
    icon=build/'guidebook.smdh'
    if isMain:shutil.copy2(args.main_icon.resolve(),icon)
    else:run([private/'.tools/bannertool/windows-x86_64/bannertool.exe','makesmdh','-s',homeName,'-l','Mobile Guidebook preview','-p','Chaotic MW3DS','-f','visible,allow3d,recordusage,extendedbanner','-i',private/'assets/mw3ds-home-icon-48.png','-o',icon])
    romfs=build/('guidebook-romfs' if args.embed_guidebook else 'empty-romfs');romfs.mkdir(exist_ok=True)
    bundled={}
    if args.embed_guidebook:
        pack=args.guidebook_pack.resolve() if args.guidebook_pack else out/'mobile-guidebook-pack/guidebook'
        audit=json.loads((pack/'coverage-audit.json').read_text(encoding='utf-8'))
        if not audit.get('readyWithSourceFallbacks'):raise ValueError('Guidebook coverage audit must pass before embedding')
        spec=importlib.util.spec_from_file_location('guidebook_package',ROOT/'tools/guidebook/package_preview.py')
        helper=importlib.util.module_from_spec(spec);spec.loader.exec_module(helper)
        paths=helper.runtime_files(pack)
        target=romfs/'guidebook'
        expected={path.relative_to(pack).as_posix() for path in paths}
        if target.exists():
            actual={path.relative_to(target).as_posix() for path in target.rglob('*') if path.is_file()}
            if actual-expected:raise ValueError('Use a fresh staging directory; obsolete bundled files were found')
        checksums=[];total=0
        for path in paths:
            dest=target/path.relative_to(pack);dest.parent.mkdir(parents=True,exist_ok=True)
            sha=helper.digest(path)
            if not dest.is_file() or helper.digest(dest)!=sha:shutil.copy2(path,dest)
            if helper.digest(dest)!=sha:raise ValueError('Bundled content copy mismatch: '+str(path))
            checksums.append(sha+'  '+path.relative_to(pack).as_posix()+'\n');total+=path.stat().st_size
        manifest=''.join(checksums)
        (build/'guidebook-content-checksums.sha256').write_text(manifest,encoding='utf-8')
        bundled=dict(files=len(paths),bytes=total,manifestSha256=hashlib.sha256(manifest.encode()).hexdigest(),
                     indexSha256=helper.digest(pack/'index.tsv'),images=audit['imagesReady'])
        print('Bundled audited Guidebook: '+str(len(paths))+' files',flush=True)
    else:assert not any(romfs.iterdir())
    cia=out/('MW3DS-Latest-Guidebook.cia' if isMain else 'Chaotic-MW3DS-Nov12-Test.cia')
    definitions=dict(APP_TITLE='MW3DS' if isMain else 'MW3DSGBK',APP_PRODUCT_CODE='CTR-P-MW3D' if isMain else 'CTR-P-MW3G',APP_UNIQUE_ID='0xF3D50' if isMain else f'0x{(int(titleId,16) >> 8) & 0xFFFFF:X}',APP_ROMFS=str(romfs),APP_CATEGORY='Application',APP_USE_ON_SD='true',APP_ENCRYPTED='false',APP_MEMORY_TYPE='Application',APP_SYSTEM_MODE='64MB',APP_SYSTEM_MODE_EXT='178MB',APP_CPU_SPEED='804MHz',APP_ENABLE_L2_CACHE='true',APP_VERSION_MAJOR='0')
    banner=private/'build/banner-goty.bnr'
    run([private/'.tools/ctr/makerom.exe','-f','cia','-o',cia,'-elf',elf,'-rsf',ROOT/'tools/build/mw3ds.rsf','-icon',icon,'-banner',banner,'-exefslogo','-target','t','-ver',str(titleVersion),*[f'-D{k}={v}' for k,v in definitions.items()]])
    spec=importlib.util.spec_from_file_location('check',ROOT/'tools/build/check-home-banner.py')
    check=importlib.util.module_from_spec(spec);spec.loader.exec_module(check)
    raw=cia.read_bytes();content,files=check.cia_exefs(raw)
    assert struct.unpack_from('<Q',content,0x118)[0]==int(titleId,16)
    assert homeName in files['icon'].decode('utf-16-le',errors='ignore')
    if isMain:assert files['icon']==args.main_icon.resolve().read_bytes()
    header,_,_,cert,ticket,_,_,_=struct.unpack_from('<IHHIIIIQ',raw)
    align=lambda n:(n+63)&~63
    tmd=sum(map(align,(header,cert,ticket)))
    assert raw[tmd:tmd+4]==bytes.fromhex('00010004')
    assert raw[tmd+0x140+0x4c:tmd+0x140+0x54].hex()==titleId.lower()
    assert int.from_bytes(raw[tmd+0x140+0x9c:tmd+0x140+0x9e],'big')==titleVersion
    metadata=check.verify(banner.read_bytes(),icon.read_bytes(),raw)
    metadata.update(titleId=titleId,titleVersion=titleVersion,homeName=homeName,storage=storage,target=args.target,
                    guidebookData='romfs:/guidebook' if args.embed_guidebook else 'sdmc:/3ds/mw3ds/guidebook',
                    sharedGameData='sdmc:/3ds/mw3ds/data',cia=cia.name,sha256=hashlib.sha256(raw).hexdigest(),
                    sourceFiles=sourceHashes,embedsGameData=False,embedsGuidebookData=args.embed_guidebook,bundledGuidebook=bundled,published=False)
    (out/receiptName).write_text(json.dumps(metadata,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in metadata.items() if k!='sourceFiles'},indent=2),flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--artwork-root',type=Path,required=True,help='Read-only private owner project containing banner/icon and makerom')
    p.add_argument('--luajit',type=Path,required=True,help='ARM LuaJIT src directory containing headers and libluajit.a')
    p.add_argument('--devkitpro',type=Path,default=Path(os.environ.get('DEVKITPRO','C:/msys64/opt/devkitpro')))
    p.add_argument('--title-version',type=int,help='Default: preserve the version for identical source, otherwise increment')
    p.add_argument('--embed-guidebook',action='store_true',help='Include the complete audited personal Guidebook for a single verified CIA update')
    p.add_argument('--target',choices=('preview','main'),default='preview',help='Main updates the existing MW3DS HOME title and retains its save/settings paths')
    p.add_argument('--guidebook-pack',type=Path,help='Path to an existing audited Guidebook pack')
    p.add_argument('--main-icon',type=Path,help='Existing main-title SMDH for an explicitly requested main update')
    main(p.parse_args())
