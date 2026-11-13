"""Package the separate personal Guidebook preview and its audited runtime data.

Excludes source caches, original game data and saves. Refuses incomplete packs;
source-side broken section links remain explicitly reported in the manifest.
"""
import argparse, hashlib, json, zipfile
from pathlib import Path


def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda:source.read(1024*1024),b''):h.update(chunk)
    return h.hexdigest()


def runtime_files(pack):
    # Incremental conversions can leave obsolete fragments behind. Package
    # exactly the active index, including section navigation/contents files.
    runtime=[]
    for line in (pack/'index.tsv').read_text(encoding='utf-8').splitlines():
        row=line.split('\t');pid=int(row[0]);parts=int(row[2])
        if len(row)>4 and int(row[4]):continue
        folder=pack/'pages'/f'{pid%64:02x}'
        runtime.extend(folder/f'{pid}-{part}.json' for part in range(parts))
        runtime.extend(folder/f'{pid}-{kind}.json' for kind in ('nav','contents'))
    for request in json.loads((pack/'image-requests.json').read_text(encoding='utf-8')):
        key=request['key'];folder=pack/'images'/key[:2]
        runtime.extend(folder/(key+suffix) for suffix in ('.t3x','.json'))
    for path in sorted(set(runtime)):
        if not path.is_file():raise ValueError('Missing runtime file: '+str(path))
    for name in ('index.tsv','manifest.json','coverage-audit.json','image-requests.json'):
        runtime.append(pack/name)
    return sorted(set(runtime))


def main(args):
    root=Path(__file__).resolve().parents[2]
    pack=args.pack.resolve();cia=args.cia.resolve();output=args.output.resolve()
    audit=json.loads((pack/'coverage-audit.json').read_text(encoding='utf-8'))
    if not audit.get('readyWithSourceFallbacks'):
        raise ValueError('Finish article, destination, converter-anchor and image coverage before packaging')
    if audit.get('imageProfiles')!={'compact-3ds-v1':audit['imageReferences']}:
        raise ValueError('Every image must use the compact texture profile')
    package=json.loads(args.package_receipt.resolve().read_text(encoding='utf-8'))
    if digest(cia)!=package['sha256']:raise ValueError('Installer hash differs from the build receipt')
    for name,expected in package['sourceFiles'].items():
        source=(root/name).read_text(encoding='utf-8-sig').replace('\r\n','\n')
        if hashlib.sha256(source.encode()).hexdigest()!=expected:
            raise ValueError('Installer needs rebuilding after source edit: '+name)
    embedded=package.get('embedsGuidebookData',False)
    files=[(cia,cia.name)]
    if not embedded:
        files.extend((path,'3ds/mw3ds/guidebook/'+path.relative_to(pack).as_posix()) for path in runtime_files(pack))
    else:
        files.extend((pack/name,'guidebook-audit/'+name) for name in ('manifest.json','coverage-audit.json'))
    hashes={name:digest(path) for path,name in files}
    install_note=('The complete Guidebook is bundled in the CIA; no separate content copy is needed.' if embedded
                  else "Copy this ZIP's 3ds folder into the SD root, merging folders.")
    readme=f'''Chaotic MW3DS Mobile Guidebook - personal preview

Install {cia.name} with your existing installer. It appears as
"{package['homeName']}" (title ID {package['titleId']}, version {package['titleVersion']}).
{install_note}
Existing read-only game data is required at /3ds/mw3ds/data; it is not included.
App state remains at {package['storage']}.
Open Mobile Guidebook from the in-game pause menu.
This archive contains no game data or saves.
{'This updates the existing main MW3DS HOME icon and retains its save/settings paths.' if package.get('target')=='main' else 'This separate preview does not replace Latest or Test.'}

Coverage: {audit['entries']} indexed names, {audit['canonicalArticles']} canonical records,
{audit['aliases']} aliases, {audit['commandLinks']} editable command actions,
{audit['imagesReady']} of {audit['imageReferences']} images.
Photos: up to 256 pixels, ETC1. Maps/diagrams: up to 512 pixels, RGB565.
All images are bounded to one retained viewer texture, released on exit.
Quest item locations and all ten Propylon Indices are linked from Home.
Command links open an editable preview. Only pressing Run executes a command.

{len(audit['sourceBrokenSectionLinks'])} section links were already broken in the pinned source.
They open the complete article with a missing-section notice. No converter
headings or internal article destinations are missing. The strict complete flag
remains false to expose those source warnings; readyWithSourceFallbacks is true.

UESP article text: CC BY-SA 2.5, with original article/history/revision links.
Image rights vary; preserve each image's metadata and source-file attribution.
This personal snapshot does not establish permission to redistribute every image.
No public release or GitHub submission has been made.

Native and ARM emulator checks passed. Physical-device reading comfort, touch
comfort and performance still need testing. checksums.sha256 covers all files.
'''
    hashes['README.txt']=hashlib.sha256(readme.encode()).hexdigest()
    output.parent.mkdir(parents=True,exist_ok=True);temporary=output.with_suffix('.zip.tmp')
    with zipfile.ZipFile(temporary,'w',zipfile.ZIP_DEFLATED,compresslevel=6,allowZip64=True) as archive:
        for path,name in files:archive.write(path,name)
        archive.writestr('README.txt',readme)
        archive.writestr('checksums.sha256',''.join(f'{sha}  {name}\n' for name,sha in sorted(hashes.items())))
    with zipfile.ZipFile(temporary) as archive:
        bad=archive.testzip()
        if bad:raise ValueError('ZIP CRC failed: '+bad)
        for name,expected in hashes.items():
            if hashlib.sha256(archive.read(name)).hexdigest()!=expected:
                raise ValueError('Packaged file hash mismatch: '+name)
    temporary.replace(output)
    receipt=dict(path=str(output),sha256=digest(output),zipBytes=output.stat().st_size,
                 runtimeFiles=len(files),runtimeBytes=sum(p.stat().st_size for p,_ in files),
                 crcVerified=True,everyFileHashVerified=True,gameDataIncluded=False,savesIncluded=False,
                 titleId=package['titleId'],titleVersion=package['titleVersion'],embedsGuidebookData=embedded,audit=audit)
    output.with_suffix('.json').write_text(json.dumps(receipt,indent=2),encoding='utf-8')
    print(json.dumps({k:v for k,v in receipt.items() if k!='audit'}))
    return 0


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--pack',type=Path,default=Path('build/mobile-guidebook-pack/guidebook'))
    p.add_argument('--cia',type=Path,default=Path('build/Chaotic-MW3DS-Guidebook-Preview.cia'))
    p.add_argument('--output',type=Path,default=Path('build/Chaotic-MW3DS-Guidebook-Preview.zip'))
    p.add_argument('--package-receipt',type=Path,default=Path('build/guidebook-package.json'))
    raise SystemExit(main(p.parse_args()))
