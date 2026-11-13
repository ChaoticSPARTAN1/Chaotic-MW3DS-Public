"""Resumable, revision-pinned UESP inventory and expanded article acquisition.

Uses UESP's MediaWiki API, never an external mirror. One request at a time,
maxlag and backoff; no browser challenges or authentication are bypassed.
The cache and article pack are local data, not source-repository material.
"""
from __future__ import annotations
import argparse, datetime, hashlib, json, time, urllib.error, urllib.parse, urllib.request
from pathlib import Path

API = 'https://en.uesp.net/w/api.php'
AGENT = 'ChaoticMW3DS-MobileGuidebook/0.1 (personal offline article reader)'
NAMESPACES = {110: 'Morrowind', 112: 'Tribunal', 114: 'Bloodmoon', 122: 'Tes3Mod'}
SEEDS = ['Morrowind:Morrowind', 'Tribunal:Tribunal', 'Bloodmoon:Bloodmoon',
         'Morrowind:Quests', 'Morrowind:Items', 'Morrowind:Console',
         'Morrowind:Balmora', 'Morrowind:Weapons', 'Morrowind:Plugins',
         'Tes3Mod:Scripting', 'Tes3Mod:Alphabetical Function List', 'Tes3Mod:AddItem']

def save(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(value, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
    temporary.replace(path)

class Client:
    def __init__(self, interval=.35):
        self.last = 0.; self.interval = interval

    def query(self, **params):
        url = API + '?' + urllib.parse.urlencode(dict(format='json', maxlag=5, **params))
        for attempt in range(5):
            time.sleep(max(0, self.last + self.interval - time.monotonic()))
            self.last = time.monotonic()
            try:
                req = urllib.request.Request(url, headers={'User-Agent': AGENT, 'Accept': 'application/json'})
                with urllib.request.urlopen(req, timeout=60) as response:
                    result = json.load(response)
                if 'error' not in result: return result
                if result['error'].get('code') not in ('maxlag', 'ratelimited', 'readonly'):
                    raise RuntimeError(str(result['error']))
                problem = str(result['error'])
            except urllib.error.HTTPError as exc:
                # Respect denial. Retrying a challenge with another identity is not supported.
                if exc.code in (401, 403): raise
                if exc.code not in (429, 500, 502, 503, 504): raise
                problem = str(exc)
            except (TimeoutError, urllib.error.URLError) as exc:
                problem = str(exc)
            time.sleep(min(30, 2 ** (attempt + 1)))
        raise RuntimeError(problem)

def inventory(client, cache):
    path = cache / 'inventory.json'
    if path.exists(): return json.loads(path.read_text(encoding='utf-8'))
    pages = []
    for ns, name in NAMESPACES.items():
        continuation = {}
        while True:
            result = client.query(action='query', list='allpages', apnamespace=ns,
                                  aplimit=500, **continuation)
            pages.extend(result['query']['allpages'])
            continuation = result.get('continue', {})
            print(f'inventory {name}: {sum(p["ns"] == ns for p in pages)}', flush=True)
            if not continuation: break
    result = dict(capturedAt=datetime.datetime.now().astimezone().isoformat(), namespaces=NAMESPACES,
                  rights=client.query(action='query', meta='siteinfo', siprop='rightsinfo')['query']['rightsinfo'],
                  pages=pages)
    save(path, result)
    return result

def acquire(args):
    cache = args.cache.resolve(); cache.mkdir(parents=True, exist_ok=True)
    client = Client(args.interval)
    items = inventory(client, cache)
    if args.inventory_only:return 0
    # Preserve the source reuse terms with the snapshot.
    if not (cache / 'copyright.json').exists():
        save(cache / 'copyright.json', client.query(action='parse', page='UESPWiki:Copyright and Ownership', prop='text|revid'))
    pages = items['pages']
    dependencyPath=cache/'dependencies.json'
    if dependencyPath.exists():pages=pages+json.loads(dependencyPath.read_text(encoding='utf-8'))
    redirectPath=cache/'redirects.json'
    aliases=json.loads(redirectPath.read_text(encoding='utf-8')) if redirectPath.exists() else {}
    priority = {title.casefold(): i for i, title in enumerate(SEEDS)}
    pages = sorted(pages, key=lambda p: (priority.get(p['title'].casefold(), 999), str(p['pageid']) in aliases, p['pageid']))
    if args.limit: pages = pages[:args.limit]
    progress = dict(expected=len(pages), requested=len(pages), downloaded=0, cached=0, aliases=0, errors=[])
    for page in pages:
        path = cache / 'pages' / f'{page["pageid"] % 64:02x}' / f'{page["pageid"]}.json'
        alias=aliases.get(str(page['pageid']),{})
        if alias.get('id',0)>0:
            save(path,dict(requested=page,alias=aliases[str(page['pageid'])]))
            progress['aliases']+=1
        elif path.exists() and not (alias.get('missingTarget') and 'parse' not in json.loads(path.read_text(encoding='utf-8'))):
            progress['cached'] += 1
        else:
            try:
                options={} if alias.get('missingTarget') else dict(redirects=1)
                result = client.query(action='parse', page=page['title'],**options,
                                      prop='text|revid|displaytitle|images|sections|links')
                result['requested'] = page
                save(path, result)
                progress['downloaded'] += 1
            except Exception as exc:
                progress['errors'].append(dict(page=page, error=str(exc)))
                save(cache / 'progress.json', progress)
                print(f'ERROR {page["title"]}: {exc}', flush=True)
                if isinstance(exc, urllib.error.HTTPError) and exc.code in (401, 403):
                    raise RuntimeError('UESP denied this request; stopped rather than bypass access restrictions.') from exc
        total = progress['cached'] + progress['downloaded'] + progress['aliases'] + len(progress['errors'])
        if total % 25 == 0:
            save(cache / 'progress.json', progress)
            print(f'articles {total}/{len(pages)}; new {progress["downloaded"]}; errors {len(progress["errors"])}', flush=True)
    progress['complete'] = not progress['errors'] and not args.limit
    save(cache / 'progress.json', progress)
    print(json.dumps(progress), flush=True)
    return 0 if not progress['errors'] else 1

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cache', type=Path, default=Path('build/guidebook-cache'))
    p.add_argument('--interval', type=float, default=.35, help='Minimum seconds between requests; serial only')
    p.add_argument('--limit', type=int, default=0, help='Development sample only; zero means entire inventory')
    p.add_argument('--inventory-only',action='store_true',help='Capture names before resolving aliases; do not fetch articles yet')
    raise SystemExit(acquire(p.parse_args()))
