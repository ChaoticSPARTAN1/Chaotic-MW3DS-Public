"""Import image files exported from an ordinarily rendered UESP browser page.

Accepts the browser pageAssets bundle manifest, not cookies or authentication
tokens. No requests to the image host are made by this importer. Unrelated page
assets are ignored, and existing pack textures are preserved.
"""
import argparse, hashlib, json, re, shutil, urllib.parse
from pathlib import Path
from types import SimpleNamespace
from acquire import save
from acquire_images import main as encode

def filename(value):
    value=urllib.parse.unquote(value).replace('_',' ').casefold()
    value=re.sub(r'^\d+px-','',value)
    return value[:-4] if value.endswith('.svg.png') else value

def main(args):
    pack=args.output.resolve();manifest=args.manifest.resolve()
    bundle=json.loads(manifest.read_text(encoding='utf-8'))
    requests=json.loads((pack/'image-requests.json').read_text(encoding='utf-8'))
    byname={filename(r['title'][5:]):r for r in requests}
    stamp=hashlib.sha256(manifest.read_bytes()).hexdigest()[:16]
    stage=pack.parent/'browser-imports'/stamp;archive=stage/'archive'
    archive.mkdir(parents=True,exist_ok=True)
    selected={};assets={};quality={}
    for asset in bundle.get('assets',[]):
        url=urllib.parse.urlparse(asset.get('url',''))
        if asset.get('kind')!='image' or url.hostname not in ('images.uesp.net','en.uesp.net'):continue
        request=byname.get(filename(asset.get('name','')))
        if not request:continue
        key=request['key'];target=pack/'images'/key[:2]/(key+'.t3x')
        if target.exists() and target.with_suffix('.json').exists():continue
        source=Path(asset['path'])
        if not source.is_file() or not 0<source.stat().st_size<=24*1024*1024:
            raise ValueError('Exported image is missing or exceeds the source budget')
        rank=('/thumb/' not in url.path,source.stat().st_size)
        if key in quality and rank<=quality[key]:continue
        shutil.copy2(source,archive/(key+'.image'))
        selected[key]=request;assets[key]=asset;quality[key]=rank
    if not selected:
        print('No new matching guidebook images in this browser bundle.');return 0
    save(stage/'image-requests.json',list(selected.values()))
    result=encode(SimpleNamespace(output=stage,cache=args.cache,limit=0,
                    archive=archive,cached_only=True,metadata_only=False,
                    workers=getattr(args,'workers',2),tex3ds=args.tex3ds))
    imported=[]
    for key,request in selected.items():
        source=stage/'images'/key[:2]/(key+'.t3x')
        if not source.exists() or not source.with_suffix('.json').exists():continue
        target=pack/'images'/key[:2]/source.name;target.parent.mkdir(parents=True,exist_ok=True)
        metadata=json.loads(source.with_suffix('.json').read_text(encoding='utf-8'))
        metadata['acquisition']={'method':'browser page asset export','assetUrl':assets[key]['url']}
        shutil.copy2(source,target);save(target.with_suffix('.json'),metadata)
        imported.append(dict(key=key,title=request['title']))
    save(stage/'import-receipt.json',dict(manifest=str(manifest),imported=imported,
                                        imageHostRequests=False,existingTexturesPreserved=True))
    print(json.dumps(dict(imported=imported,receipt=str(stage/'import-receipt.json'))))
    return result

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('manifest',type=Path)
    p.add_argument('--output',type=Path,default=Path('build/mobile-guidebook-pack/guidebook'))
    p.add_argument('--cache',type=Path,default=Path('build/guidebook-image-cache'))
    p.add_argument('--tex3ds',type=Path,default=Path('C:/msys64/opt/devkitpro/tools/bin/tex3ds.exe'))
    p.add_argument('--workers',type=int,choices=range(1,5),default=2)
    raise SystemExit(main(p.parse_args()))
