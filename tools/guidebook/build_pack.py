"""Reflow expanded UESP HTML into bounded native 3DS reader fragments.

Dependencies: beautifulsoup4, Pillow. Article data remains CC BY-SA 2.5;
image metadata is retained separately and never treated as blanket-free art.
"""
from __future__ import annotations
import argparse, hashlib, html, json, re, sys, unicodedata, urllib.parse, zlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / '.tools/guidebook-deps'))
from bs4 import BeautifulSoup, NavigableString, Comment
from acquire import save
PUNCTUATION=str.maketrans({'“':'"','”':'"','‘':"'",'’':"'",'–':'-','—':'-','…':'...','•':'-','·':' | '})

def normal(title):
    title = urllib.parse.unquote(title).replace('_', ' ').strip()
    for prefix in ('Morrowind Mod:', 'MorrowindMod:', 'Morrowind_Mod:'):
        if title.casefold().startswith(prefix.casefold()): title = 'Tes3Mod:' + title[len(prefix):]
    return title.casefold()

def image_key(title): return hashlib.sha256(normal(title).encode()).hexdigest()[:24]

def anchor_key(value):
    # Older MediaWiki headings escape UTF-8 bytes as .XX rather than %XX.
    value=re.sub(r'((?:\.[0-9A-Fa-f]{2})+)',lambda m:bytes.fromhex(m[0].replace('.','')).decode('utf-8',errors='replace'),value)
    return unicodedata.normalize('NFC',urllib.parse.unquote(value).replace(' ','_'))

class Reflow:
    def __init__(self, page, known):
        self.page = page; self.known = known
        self.parts = []; self.length = 0; self.links = []; self.anchors = []; self.images = {}
        self.commands = []; self.last = ''
        self.quest_tables = {}

    def add(self, text):
        text = text.replace('\r', '').replace('\xa0', ' ')
        # Typographic punctuation is normalized for the game's fallback font;
        # names and non-Latin article content remain Unicode.
        text=text.translate(PUNCTUATION)
        self.parts.append(text); self.length += len(text.encode('utf-8')); self.last = text[-2:]

    def newline(self):
        if self.length and not self.last.endswith('\n'): self.add('\n')

    def linked(self, label, target):
        start = self.length; self.add(label)
        if self.length > start:self.links.append(dict(begin=start, end=self.length, target=target))

    def command(self, value):
        value = html.unescape(value).translate(PUNCTUATION).strip().strip('`')
        if '\n' in value or not value or len(value.encode()) > 240:return
        token = re.match(r'(?:(?:"[^"\n]+"|[\w]+)\s*->\s*)?([a-zA-Z][a-zA-Z0-9_]*)', value)
        if not token or token.group(1).casefold() not in self.known:return
        if value in self.commands:return
        self.commands.append(value)
        self.add(' '); self.linked('[Use command]', 'command:' + value)

    def walk(self, node):
        if isinstance(node,Comment):return
        if isinstance(node, NavigableString):
            value=re.sub(r'\s+', ' ', str(node))
            if not self.length or self.last.endswith('\n'):value=value.lstrip(' ')
            if value:self.add(value)
            return
        if not getattr(node, 'name', None):return
        if node.name in ('script','style','noscript'):return
        if node.name == 'table':
            rows=[r for r in node.find_all('tr') if r.find_parent('table') is node]
            headers=[r.get_text(' ',strip=True) for r in rows[:3]]
            if any('Journal Entry' in value and 'Index' in value for value in headers):
                for value in headers:
                    match=re.search(r'\(([A-Za-z][A-Za-z0-9_]*)\)\s*$',value)
                    if match:self.quest_tables[id(node)]=match[1];break
        classes = set(node.get('class', []))
        if classes & {'mw-editsection','noprint','toc','magnify'}:return
        if node.name == 'img':
            anchor = node.find_parent('a')
            href = anchor.get('href','') if anchor else ''
            title = urllib.parse.unquote(href.split('/wiki/',1)[-1]).replace('_',' ')
            if not title.startswith('File:'):return
            if any(word in title.casefold() for word in ('padlock-', 'icon-delete','icon-edit','icon-search')):return
            key = image_key(title)
            self.images[key] = dict(title=title, source='https://en.uesp.net/wiki/' + urllib.parse.quote(title.replace(' ','_'),safe=':'), key=key)
            self.newline();self.linked('[View image: ' + title[5:] + ']', 'image:'+key)
            self.add(' ');self.linked('[Image credits]','credits:'+key);self.newline();return
        block = node.name in ('p','div','table','tr','li','ul','ol','dl','dt','dd','pre','blockquote') or node.name.startswith('h') and node.name[1:].isdigit()
        if block:self.newline()
        if node.get('id'):self.anchors.append(dict(name=node['id'], offset=self.length))
        if node.name == 'li':self.add('• ')
        if node.name in ('th','td') and self.last and not self.last.endswith('\n'):self.add(' | ')
        if node.name == 'a' and node.get('href') and not node.find('img'):
            href=node['href'];start=self.length
            for child in node.children:self.walk(child)
            if href.startswith('/wiki/'):
                raw=urllib.parse.unquote(href[6:]);base,sep,anchor=raw.partition('#')
                # These unnamespaced links refer to the game expansions in
                # vanilla articles. Use the corresponding offline guide home.
                base={'Tribunal':'Tribunal:Tribunal','Bloodmoon':'Bloodmoon:Bloodmoon'}.get(base,base)
                target=base.replace('_',' ')+(sep+anchor if sep else '')
            elif href.startswith('#'):target=self.page+'#'+urllib.parse.unquote(href[1:])
            elif href.startswith(('https://','http://')):target='external:'+href
            else:target='external:'+urllib.parse.urljoin('https://en.uesp.net',href)
            if self.length>start:self.links.append(dict(begin=start,end=self.length,target=target))
        elif node.name == 'pre':
            # A citation nested in a code block still needs a local destination.
            # Keep it at the start of its complete code example.
            for child in node.select('[id],a[name]'):
                self.anchors.append(dict(name=child.get('id',child.get('name')),offset=self.length))
            value=node.get_text('',strip=False).strip('\n').expandtabs(4)
            for line in value.splitlines():
                self.add(line);self.command(line);self.newline()
        else:
            for child in node.children:self.walk(child)
            if node.name in ('code','kbd','samp'):self.command(node.get_text(' ',strip=True))
        if node.name == 'tr':
            quest=self.quest_tables.get(id(node.find_parent('table')))
            cells=node.find_all('td',recursive=False)
            if quest and cells:
                stage=cells[0].get_text(' ',strip=True)
                if re.fullmatch(r'\d+',stage):self.command('Journal "'+quest+'" '+stage)
        if block:self.newline()

    def fragments(self, maximum=14000):
        raw=''.join(self.parts).encode('utf-8');result=[];offset=0
        while offset<len(raw):
            end=min(len(raw),offset+maximum)
            if end<len(raw):
                cut=raw.rfind(b'\n',offset+maximum//2,end)
                if cut>offset:end=cut+1
                # Never split a clickable token or a UTF-8 codepoint.
                for link in self.links:
                    if link['begin']<end<link['end']:end=link['begin'] if link['begin']>offset else link['end']
                while end<len(raw) and raw[end]&0xc0==0x80:end-=1
            links=[dict(begin=l['begin']-offset,end=l['end']-offset,target=l['target']) for l in self.links if offset<=l['begin']<l['end']<=end]
            links.sort(key=lambda link:link['target'].startswith('command:'))
            anchors=[dict(name=a['name'],offset=a['offset']-offset) for a in self.anchors if offset<=a['offset']<end]
            result.append(dict(text=raw[offset:end].decode('utf-8'),links=links,anchors=anchors))
            offset=end
        return result or [dict(text='This source page has no article text.',links=[],anchors=[])]

def build(args):
    cache=args.cache.resolve();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    inventory=json.loads((cache/'inventory.json').read_text(encoding='utf-8'))
    baseCount=len(inventory['pages'])
    if (cache/'dependencies.json').exists():inventory['pages']+=json.loads((cache/'dependencies.json').read_text(encoding='utf-8'))
    aliases=json.loads((cache/'redirects.json').read_text(encoding='utf-8')) if (cache/'redirects.json').exists() else {}
    known={p['title'].split(':',1)[-1].casefold() for p in inventory['pages'] if p['ns']==122 and re.fullmatch('[A-Za-z][A-Za-z0-9_]*',p['title'].split(':',1)[-1])}
    known.update(x.casefold() for x in ('Journal','AddItem','RemoveItem','AddSpell','RemoveSpell','COC','COE','TCL','TGM','ToggleCollision','ToggleGodMode','ToggleAI','GetPos','SetPos','GetAngle','SetAngle','SetScale','GetScale','SetLevel','GetLevel','FillJournal','SetJournalIndex','GetJournalIndex','Resurrect','Unlock','Lock','PlaceAtPC','SetHealth','SetMagicka','SetFatigue','SetStrength','SetSpeed'))
    rows=[];images={};audit=dict(expectedPages=len(inventory['pages']),baseInventory=baseCount,sharedDependencies=len(inventory['pages'])-baseCount,convertedPages=0,aliasPages=0,missingPages=[],errors=[],images=0,commands=0,links=0)
    for page in inventory['pages']:
        pid=page['pageid'];path=cache/'pages'/f'{pid%64:02x}'/f'{pid}.json'
        if aliases.get(str(pid),{}).get('id',0)>0:continue
        if not path.exists():audit['missingPages'].append(page);continue
        try:
            source=json.loads(path.read_text(encoding='utf-8'))['parse']
            soup=BeautifulSoup(source['text']['*'],'html.parser')
            root=soup.select_one('.mw-parser-output') or soup
            parser=Reflow(page['title'],known);parser.walk(root)
            if aliases.get(str(pid),{}).get('missingTarget'):
                parser.add('\nSource notice: this redirect points to a page that does not exist on UESP at this snapshot. The redirect text above is preserved.\n')
            sourceurl='https://en.uesp.net/wiki/'+urllib.parse.quote(source['title'].replace(' ','_'),safe=':')
            history='https://en.uesp.net/w/index.php?'+urllib.parse.urlencode(dict(title=source['title'],action='history'))
            parser.newline();parser.add('\nSOURCE & CREDITS\nUESP contributors · CC BY-SA 2.5\nAdapted for a small screen; content revision '+str(source['revid'])+'.\n')
            parser.linked('Original article', 'external:'+sourceurl);parser.add(' · ');parser.linked('Author history','external:'+history)
            fragments=parser.fragments()
            contents=[]
            navigation={}
            for i,fragment in enumerate(fragments):
                for anchor in fragment['anchors']:
                    dest=dict(part=i,offset=anchor['offset'])
                    navigation[anchor['name']]=dest
                    navigation.setdefault(anchor_key(anchor['name']),dest)
                fragment.update(format=1,title=page['title'],revision=source['revid'],source=sourceurl,history=history,part=i,parts=len(fragments))
                if len(json.dumps(fragment,ensure_ascii=False).encode('utf-8'))>196608:raise ValueError('Fragment exceeds native reader budget')
                save(out/'pages'/f'{pid%64:02x}'/f'{pid}-{i}.json',fragment)
            save(out/'pages'/f'{pid%64:02x}'/f'{pid}-nav.json',navigation)
            for section in source.get('sections',[]):
                contents.append(dict(label=BeautifulSoup(section['line'],'html.parser').get_text(' ',strip=True),anchor=section['anchor'],level=section['toclevel']))
            save(out/'pages'/f'{pid%64:02x}'/f'{pid}-contents.json',contents)
            rows.append((pid,page['title'],len(fragments),page['ns'],0,''))
            images.update(parser.images);audit['convertedPages']+=1;audit['commands']+=len(parser.commands);audit['links']+=len(parser.links)
        except Exception as exc:audit['errors'].append(dict(page=page,error=str(exc)))
    # Unconverted pages are still searchable, with a clear source/cache error.
    included={r[0]:r[2] for r in rows}
    for page in inventory['pages']:
        pid=page['pageid'];alias=aliases.get(str(pid))
        if not alias or alias.get('id',0)<=0:continue
        parts=included.get(alias['id'],0)
        rows.append((pid,page['title'],parts,page['ns'],alias['id'],alias.get('anchor','')))
        if parts:audit['convertedPages']+=1;audit['aliasPages']+=1
        else:audit['missingPages'].append(page)
        included[pid]=parts
    rows.extend((p['pageid'],p['title'],0,p['ns'],0,'') for p in inventory['pages'] if p['pageid'] not in included)
    rows.sort(key=lambda r:normal(r[1]))
    (out/'index.tsv').write_text(''.join(f'{pid}\t{title}\t{parts}\t{ns}\t{dest}\t{anchor}\n' for pid,title,parts,ns,dest,anchor in rows),encoding='utf-8')
    save(out/'image-requests.json',list(images.values()))
    audit['images']=len(images);audit['complete']=audit['convertedPages']==audit['expectedPages'] and not audit['errors']
    save(out/'audit.json',audit)
    save(out/'manifest.json',dict(format=1,name='Mobile Guidebook',source='UESP',license='CC BY-SA 2.5',licenseUrl='https://creativecommons.org/licenses/by-sa/2.5/',snapshot=inventory['capturedAt'],pages=audit['expectedPages'],available=audit['convertedPages'],images=audit['images'],textComplete=audit['complete'],complete=False,mediaAuditRequired=True,articleDataRedistributableUnder='CC BY-SA 2.5',imageRights='See per-image metadata; no blanket redistribution permission.'))
    print(json.dumps({k:v for k,v in audit.items() if k not in ('missingPages','errors')})+'; conversion errors '+str(len(audit['errors'])),flush=True)
    return 0 if not audit['errors'] else 1

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cache',type=Path,default=Path('build/guidebook-cache'))
    p.add_argument('--output',type=Path,default=Path('build/mobile-guidebook-pack/guidebook'))
    raise SystemExit(build(p.parse_args()))
