"""Resolve article aliases in batches, preserving section destinations.

Many item/NPC names redirect into a shared table. Download the canonical
article once, keep every alias searchable, and open its actual section.
"""
import argparse,json
from pathlib import Path
from acquire import Client,NAMESPACES,save

def main(cache):
    inv=json.loads((cache/'inventory.json').read_text(encoding='utf-8'))
    ids={p['title']:p['pageid'] for p in inv['pages']};client=Client(.35);redirects=[]
    for ns in NAMESPACES:
        continuation={}
        while True:
            x=client.query(action='query',list='allpages',apnamespace=ns,apfilterredir='redirects',aplimit=500,**continuation)
            redirects.extend(x['query']['allpages']);continuation=x.get('continue',{})
            if not continuation:break
    aliases={};dependencies={}
    for start in range(0,len(redirects),40):
        batch=redirects[start:start+40]
        x=client.query(action='query',titles='|'.join(p['title'] for p in batch),redirects=1,prop='info')
        edges={r['from']:r for r in x['query'].get('redirects',[])}
        normalized={r['from']:r['to'] for r in x['query'].get('normalized',[])}
        resolved={p['title']:p for p in x['query'].get('pages',{}).values() if 'missing' not in p}
        for p in batch:
            title=normalized.get(p['title'],p['title']);anchor='';seen=set()
            while title in edges and title not in seen:
                seen.add(title);edge=edges[title];title=edge['to'];anchor=edge.get('tofragment',anchor)
            if title in ids:aliases[str(p['pageid'])]=dict(id=ids[title],title=title,anchor=anchor)
            elif title in resolved:
                dest=resolved[title];dependencies[dest['pageid']]={k:dest[k] for k in ('pageid','ns','title')}
                aliases[str(p['pageid'])]=dict(id=dest['pageid'],title=title,anchor=anchor,sharedDependency=True)
            else:aliases[str(p['pageid'])]=dict(id=0,title=title,anchor=anchor,missingTarget=True)
        save(cache/'redirects.json',aliases)
        save(cache/'dependencies.json',list(dependencies.values()))
        print(f'aliases {min(start+40,len(redirects))}/{len(redirects)}',flush=True)
    print(f'{len(aliases)} searchable aliases resolved; canonical articles need only one download.')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cache',type=Path,default=Path('build/guidebook-cache'))
    main(p.parse_args().cache)
