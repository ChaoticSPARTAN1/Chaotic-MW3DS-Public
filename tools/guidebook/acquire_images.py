"""Cache source image rights and encode one bounded 3DS texture per guide image.

This creates a personal offline media pack, not a blanket-free image collection.
Every image keeps its source description, author and license metadata.
"""
from __future__ import annotations
import argparse, datetime, hashlib, io, json, re, subprocess, sys, threading, time, urllib.error, urllib.parse, urllib.request
import zipfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'.tools/guidebook-deps'))
from PIL import Image, ImageOps
from acquire import Client, AGENT, save

def clean(value):return re.sub('<[^>]+>','',str(value)).strip()
PROFILE='compact-3ds-v1'
def image_profile(title):
    detailed=bool(re.search(r'(^|[ _:-])(map|maps|diagram|chart|flowchart|schematic)([ _:.\-]|$)',title,re.I))
    return (512,'rgb565') if detailed else (256,'etc1')
def main(args):
    out=args.output.resolve();cache=args.cache.resolve();cache.mkdir(parents=True,exist_ok=True)
    requests=json.loads((out/'image-requests.json').read_text(encoding='utf-8'))
    if args.limit:requests=requests[:args.limit]
    accessBlock=Path(__file__).resolve().parents[2]/'build/guidebook-image-access-block.json'
    if accessBlock.exists() and not args.archive:
        args.cached_only=True
        print('Image access is blocked: using existing local files only; provide an authorized archive for missing images.',flush=True)
    archiveFiles={};archiveZip=None
    normalize=lambda name:urllib.parse.unquote(name).replace('_',' ').casefold()
    if args.archive:
        if args.archive.is_dir():
            archiveFiles={normalize(p.name):p for p in args.archive.rglob('*') if p.is_file()}
        else:
            archiveZip=zipfile.ZipFile(args.archive)
            archiveFiles={normalize(Path(info.filename).name):info for info in archiveZip.infolist() if not info.is_dir() and info.file_size<=24*1024*1024}
    client=Client(.4);errors=[];done=0
    # Metadata is batched; downloads use a small bounded pool with a shared
    # start-rate limit, so a slow image does not block every other article.
    for start in range(0,len(requests),20):
        batch=requests[start:start+20]
        missing=[x for x in batch if not (cache/(x['key']+'.json')).exists()]
        if missing:
            result=client.query(action='query',prop='imageinfo',titles='|'.join(x['title'] for x in missing),
                                iiprop='url|size|extmetadata',iiurlwidth=1024,redirects=1)
            found={p['title'].replace('_',' ').casefold():p for p in result.get('query',{}).get('pages',{}).values()}
            normalized={n['from'].replace('_',' ').casefold():n['to'].replace('_',' ').casefold() for n in result.get('query',{}).get('normalized',[])}
            normalized.update({n['from'].replace('_',' ').casefold():n['to'].replace('_',' ').casefold() for n in result.get('query',{}).get('redirects',[])})
            for image in missing:
                title=image['title'].replace('_',' ').casefold();page=found.get(normalized.get(title,title))
                if page and page.get('imageinfo'):save(cache/(image['key']+'.json'),page['imageinfo'][0])
        print(f'image metadata {min(start+20,len(requests))}/{len(requests)}',flush=True)
    if args.metadata_only:return 0
    lock=threading.Lock();last=[0.0];denied=threading.Event()
    def encode(image):
            key=image['key'];dest=out/'images'/key[:2];dest.mkdir(parents=True,exist_ok=True)
            texture=dest/(key+'.t3x');metadata=dest/(key+'.json')
            if texture.exists() and metadata.exists() and json.loads(metadata.read_text(encoding='utf-8')).get('profile')==PROFILE:return None
            try:
                info=json.loads((cache/(key+'.json')).read_text(encoding='utf-8'))
                # Original files avoid asking UESP to generate thousands of new
                # thumbnail sizes. Resize locally; use a thumbnail only for huge sources.
                url=info['url'] if info.get('size',0)<=20*1024*1024 else info.get('thumburl',info['url'])
                if urllib.parse.urlparse(url).hostname not in ('images.uesp.net','en.uesp.net'):raise ValueError('Unexpected image host')
                rawfile=cache/(key+'.image')
                if args.archive:
                    candidates=(key+'.image',image['title'][5:],Path(urllib.parse.urlparse(info['url']).path).name)
                    found=next((archiveFiles[normalize(name)] for name in candidates if normalize(name) in archiveFiles),None)
                    if found is None and not rawfile.exists():raise FileNotFoundError('Image not present in the supplied archive')
                    # An explicit newly exported source supersedes a stale
                    # cache entry, including an earlier truncated download.
                    if found is not None:
                        raw=archiveZip.read(found) if archiveZip else found.read_bytes()
                        if len(raw)>24*1024*1024:raise ValueError('Archived image exceeds 24 MiB source budget')
                        temporary=rawfile.with_suffix('.image.tmp');temporary.write_bytes(raw);temporary.replace(rawfile)
                elif not rawfile.exists() and args.cached_only:
                    raise FileNotFoundError('Image not cached; authorized source archive needed')
                if not rawfile.exists():
                    if denied.is_set():raise RuntimeError('Image server denied access; no further downloads attempted')
                    with lock:
                        time.sleep(max(0,last[0]+.4-time.monotonic()));last[0]=time.monotonic()
                    req=urllib.request.Request(url,headers={'User-Agent':AGENT})
                    try:
                        with urllib.request.urlopen(req,timeout=12) as response:raw=response.read(24*1024*1024+1)
                    except urllib.error.HTTPError as exc:
                        if exc.code in (401,403):
                            denied.set()
                            with lock:
                                if not accessBlock.exists():save(accessBlock,dict(observedAt=datetime.datetime.now().astimezone().isoformat(),host=urllib.parse.urlparse(url).hostname,status=exc.code,downloadsStopped=True,noBypassAttempted=True))
                        raise
                    if len(raw)>24*1024*1024:raise ValueError('Source image exceeds 24 MiB budget')
                    temporary=rawfile.with_suffix('.image.tmp');temporary.write_bytes(raw);temporary.replace(rawfile)
                raw=rawfile.read_bytes()
                if b'<svg' in raw[:2048]:
                    import resvg_py
                    raw=resvg_py.svg_to_bytes(svg_string=raw.decode('utf-8-sig'),width=min(1024,info.get('width',1024)))
                limit,fmt=image_profile(image['title'])
                with Image.open(io.BytesIO(raw)) as original:
                    img=ImageOps.exif_transpose(original).convert('RGBA')
                    background=Image.new('RGBA',img.size,(24,19,14,255));background.alpha_composite(img)
                    img=background.convert('RGB');img.thumbnail((limit,limit),Image.Resampling.LANCZOS)
                w,h=img.size
                pw=1<<max(3,(w-1).bit_length());ph=1<<max(3,(h-1).bit_length())
                canvas=Image.new('RGB',(pw,ph),(24,19,14));canvas.paste(img,(0,0))
                png=cache/(key+'.png');canvas.save(png)
                subprocess.run([str(args.tex3ds),'-f',fmt,'-q','high','-z','lz11','-o',str(texture),str(png)],check=True,capture_output=True)
                ext=info.get('extmetadata',{})
                field=lambda name:clean(ext.get(name,{}).get('value',''))
                save(metadata,dict(title=image['title'],width=w,height=h,source=image['source'],profile=PROFILE,textureFormat=fmt,encodedBytes=texture.stat().st_size,
                     descriptionUrl=info.get('descriptionurl',image['source']),author=field('Artist') or field('Credit'),
                     license=field('LicenseShortName') or field('UsageTerms') or 'See source image rights',
                     licenseUrl=field('LicenseUrl'),copyright=field('Copyrighted'),originalSha256=hashlib.sha256(rawfile.read_bytes()).hexdigest(),
                     scope='Personal offline pack; image rights differ from article text.'))
                return None
            except Exception as exc:
                return dict(image=image,error=str(exc))
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        futures={pool.submit(encode,image):image for image in requests}
        for number,future in enumerate(as_completed(futures),1):
            error=future.result()
            if error:
                errors.append(error)
                if len(errors)<=20:print('IMAGE ERROR '+error['image']['title']+': '+error['error'],flush=True)
            else:done+=1
            if number%20==0 or number==len(requests):
                save(out/'image-audit.json',dict(requested=len(requests),ready=done,errors=errors,complete=done==len(requests) and not errors))
                print(f'images {done}/{len(requests)}; errors {len(errors)}',flush=True)
            if denied.is_set():
                for pending in futures:pending.cancel()
                raise RuntimeError('Image server denied access. Stopped without bypassing it.')
    if archiveZip:archiveZip.close()
    return 0 if not errors else 1

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',type=Path,default=Path('build/mobile-guidebook-pack/guidebook'))
    p.add_argument('--cache',type=Path,default=Path('build/guidebook-image-cache'))
    p.add_argument('--tex3ds',type=Path,default=Path('C:/msys64/opt/devkitpro/tools/bin/tex3ds.exe'))
    p.add_argument('--limit',type=int,default=0)
    p.add_argument('--workers',type=int,choices=range(1,5),default=4)
    p.add_argument('--archive',type=Path,help='Authorized offline image directory or ZIP; never extracted onto disk')
    p.add_argument('--cached-only',action='store_true',help='Never access the image server')
    p.add_argument('--metadata-only',action='store_true',help='Only query the public metadata API, not image files')
    raise SystemExit(main(p.parse_args()))
