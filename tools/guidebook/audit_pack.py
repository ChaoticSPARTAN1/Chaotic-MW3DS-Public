"""Check the complete native guide index, fragments, links, anchors and media.

Reports article coverage and media coverage separately. Missing media can never
be hidden by a successful text conversion. Source-side external links are listed
as outside the chosen documentation scope, not mislabeled as local pages.
"""
from pathlib import Path
import argparse, collections, hashlib, json, urllib.parse
from build_pack import normal,anchor_key,BeautifulSoup
from acquire import save

def audit(out,cache):
    entries={};bytitle={};errors=[]
    for line in (out/'index.tsv').read_text(encoding='utf-8').splitlines():
        row=line.split('\t');pid=int(row[0]);entry=dict(id=pid,title=row[1],parts=int(row[2]),ns=int(row[3]),canonical=int(row[4]) if len(row)>4 else 0,anchor=row[5] if len(row)>5 else '')
        if pid in entries:errors.append(dict(type='duplicate-id',id=pid))
        entries[pid]=entry;bytitle[normal(entry['title'])]=entry
    namespaces=collections.Counter(e['ns'] for e in entries.values())
    missing=[e for e in entries.values() if e['parts']<=0]
    nav={};links=[];imageRefs=set();fragments=0;largest=0;bytesTotal=0;badAnchors=[];outside=set();broken=set();commands=0
    def navigation(pid):
        if pid not in nav:
            path=out/'pages'/f'{pid%64:02x}'/f'{pid}-nav.json'
            nav[pid]=json.loads(path.read_text(encoding='utf-8')) if path.exists() else {}
        return nav[pid]
    for e in entries.values():
        if e['canonical']:
            dest=entries.get(e['canonical'])
            if not dest or dest['canonical'] or dest['parts']<=0:errors.append(dict(type='unresolved-alias',page=e))
            elif e['anchor'] and anchor_key(e['anchor']) not in navigation(dest['id']):badAnchors.append(dict(source=e['title'],target=dest['title'],anchor=e['anchor']))
            continue
        for part in range(e['parts']):
            path=out/'pages'/f'{e["id"]%64:02x}'/f'{e["id"]}-{part}.json'
            try:
                raw=path.read_bytes();fragment=json.loads(raw);text=fragment['text'].encode('utf-8');fragments+=1
                largest=max(largest,len(raw));bytesTotal+=len(raw)
                if len(raw)>196608:raise ValueError('Fragment exceeds reader budget')
                if fragment['part']!=part or fragment['parts']!=e['parts']:raise ValueError('Fragment count/index mismatch')
                if not fragment.get('source') or not fragment.get('history'):raise ValueError('Missing attribution links')
                for link in fragment['links']:
                    if not 0<=link['begin']<link['end']<=len(text):raise ValueError('Invalid hyperlink byte range')
                    text[link['begin']:link['end']].decode('utf-8')
                    target=link['target']
                    if target.startswith('image:'):imageRefs.add(target[6:]);continue
                    if target.startswith('credits:'):imageRefs.add(target[8:]);continue
                    if target.startswith('command:'):commands+=1;continue
                    if target.startswith('external:'):outside.add(target[9:]);continue
                    name,sep,anchor=target.partition('#');dest=bytitle.get(normal(name))
                    if not dest:
                        if name.split(':',1)[0].casefold() in ('morrowind','tribunal','bloodmoon','tes3mod','morrowind mod','morrowindmod'):broken.add(name)
                        else:outside.add(name)
                        continue
                    if dest['canonical']:dest=entries.get(dest['canonical'],dest)
                    if sep and anchor and anchor_key(anchor) not in navigation(dest['id']):badAnchors.append(dict(source=e['title'],target=dest['title'],anchor=anchor))
            except Exception as exc:errors.append(dict(type='fragment',page=e['title'],part=part,error=str(exc)))
    imagesReady=[];missingImages=[];unknownRights=[];textureBytes=0;profiles=collections.Counter()
    for key in sorted(imageRefs):
        file=out/'images'/key[:2]/(key+'.t3x');meta=file.with_suffix('.json')
        if not file.is_file() or not meta.is_file():missingImages.append(key);continue
        try:
            info=json.loads(meta.read_text(encoding='utf-8'))
            if not (0<info['width']<=1024 and 0<info['height']<=1024):raise ValueError('Image exceeds texture budget')
            if not info.get('source'):raise ValueError('Missing image source attribution')
            imagesReady.append(key)
            textureBytes+=file.stat().st_size;profiles[info.get('profile','legacy')]+=1
            if not info.get('author') or info.get('license')=='See source image rights':unknownRights.append(key)
        except Exception as exc:errors.append(dict(type='image',key=key,error=str(exc)))
    # Compare every unresolved destination against the pinned source HTML. A
    # deleted source heading is distinct from a converter that lost a heading.
    sourceAnchors={};sourceBroken=[];omitted=[]
    for item in badAnchors:
        e=bytitle[normal(item['target'])];pid=e['id']
        if pid not in sourceAnchors:
            file=cache/'pages'/f'{pid%64:02x}'/f'{pid}.json'
            if file.exists():
                original=json.loads(file.read_text(encoding='utf-8'))
                soup=BeautifulSoup(original['parse']['text']['*'],'html.parser')
                sourceAnchors[pid]={anchor_key(n.get('id',n.get('name',''))) for n in soup.select('[id],a[name]')}
            else:sourceAnchors[pid]=None
        (sourceBroken if sourceAnchors[pid] is not None and anchor_key(item['anchor']) not in sourceAnchors[pid] else omitted).append(item)
    result=dict(entries=len(entries),byNamespace=dict(namespaces),canonicalArticles=sum(not e['canonical'] for e in entries.values()),aliases=sum(bool(e['canonical']) for e in entries.values()),
                fragments=fragments,largestFragmentBytes=largest,articleBytes=bytesTotal,missingPages=missing,errors=errors,
                missingInternalPages=sorted(broken),unresolvedSectionLinks=badAnchors,sourceBrokenSectionLinks=sourceBroken,omittedSectionLinks=omitted,outsideScopeLinks=sorted(outside),commandLinks=commands,
                imageReferences=len(imageRefs),imagesReady=len(imagesReady),missingImages=missingImages,imageRightsRequireReview=unknownRights,
                textureBytes=textureBytes,imageProfiles=dict(profiles),
                textCoverageComplete=not missing and not errors,internalPagesComplete=not broken,sectionLinksComplete=not badAnchors,converterSectionLinksComplete=not omitted,
                imagesComplete=not missingImages,readyWithSourceFallbacks=not missing and not errors and not broken and not omitted and not missingImages,
                complete=not missing and not errors and not broken and not badAnchors and not missingImages)
    save(out/'coverage-audit.json',result)
    manifestPath=out/'manifest.json'
    manifest=json.loads(manifestPath.read_text(encoding='utf-8'))
    manifest.update(textComplete=result['textCoverageComplete'],imagesAvailable=result['imagesReady'],imagesComplete=result['imagesComplete'],mediaAuditRequired=False,
                    readyWithSourceFallbacks=result['readyWithSourceFallbacks'],sourceBrokenSectionLinkCount=len(sourceBroken),complete=result['complete'])
    save(manifestPath,manifest)
    print(json.dumps({k:v for k,v in result.items() if k not in ('missingPages','errors','missingInternalPages','unresolvedSectionLinks','sourceBrokenSectionLinks','omittedSectionLinks','outsideScopeLinks','missingImages','imageRightsRequireReview')}))
    print(f'Errors {len(errors)}; unavailable pages {len(missing)}; missing internal pages {len(broken)}; section links to review {len(badAnchors)}; missing images {len(missingImages)}')
    return 0 if result['textCoverageComplete'] else 1

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,default=Path('build/mobile-guidebook-pack/guidebook'))
    p.add_argument('--cache',type=Path,default=Path('build/guidebook-cache'))
    args=p.parse_args();raise SystemExit(audit(args.output.resolve(),args.cache.resolve()))
