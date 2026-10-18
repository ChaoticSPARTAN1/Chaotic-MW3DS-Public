"""Run targeted integration/mod checks in isolated fixtures; streaming tests run serially."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import argparse, datetime, hashlib, json, subprocess, sys

ROOT=Path(__file__).resolve().parents[2]
STREAMING=['integration-streaming-camera','goty-balmora-border-roam','goty-balmora-memory-stream',
 'goty-aldruhn-memory-repeat','goty-coast-stream-reload','bug-cell-border-reload',
 'bug-outdoor-stream-textures','integration-vivec-support',
 'goty-storage-home-teleports','integration-unstuck-ground','integration-storage-home-street','integration-mages-guild-street']
FEATURES=['integration-custom-class','integration-display-look','integration-runtime',
 'goty-controls-face-swap','ui-aim-charge-minimal','ui-inventory-scrollbar','ui-inventory-touch',
 'ui-inventory-worn-scroll','ui-overencumbered-crawl','player-ready-transitions',
 'player-magic-casting-setting','goty-full-mod-catalog-touch','goty-plugin-menu',
 'goty-accurate-attack-parity','goty-area-effect-arrows-burst','impact-effects-projectile',
 'impact-effects-actor','impact-effects-toggle','goty-weapons-uncut-source','goty-weapons-uncut-spears',
 'goty-physics-melee-item','goty-physics-melee-item-off','goty-physics-actor-contact',
 'goty-physics-actor-contact-off','goty-pfmr-regeneration','goty-pfmr-toggle','goty-pfmr-menu-time',
 'goty-pfmr-atronach','goty-restore-magicka-rat','goty-restore-magicka-rat-stock',
 'goty-balmora-storage-home','goty-constant-enchant-save','goty-voiced-text','goty-voice-admire',
 'goty-voice-off','goty-voice-greetings-only','goty-voice-skip-admire','goty-voice-close-on',
 'goty-voice-close-off','goty-drowning-audio','goty-underwater-sky',
 'goty-console-lua-modes','goty-console-lua-selected','goty-console-lua-async','goty-console-lua-reload','goty-corprus-permanent-gains','goty-corprus-cure-effect',
 'goty-compass-appearance','goty-quest-compass-source-art','goty-quest-lead-compass']
HUDMODS=['goty-detect-markers-targets','goty-detect-markers-menu','goty-detect-marker-styles',
 'goty-nearby-hud-labels','native-exit-guide','goty-exit-route-groups','goty-map-travel-cross-cell',
 'goty-map-layers','goty-map-pinned-view','goty-completionist-save','goty-perfectionist-history',
 'goty-slaughterfish-audio']

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--group',choices=['streaming','features','hudmods'],required=True)
 p.add_argument('--data',type=Path,required=True);p.add_argument('--exe',type=Path,required=True)
 args=p.parse_args(); cases={'streaming':STREAMING,'features':FEATURES,'hudmods':HUDMODS}[args.group]
 stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S');out=ROOT/'build/smoke-20261017';out.mkdir(exist_ok=True)
 results=[]
 def run(case):
  cmd=[sys.executable,str(ROOT/'tools/test/run_integration_preview.py'),case,'--data',str(args.data),'--exe',str(args.exe),'--timeout','300']
  if any(s in case for s in ('voice','voiced','drowning','aldruhn-memory','slaughterfish')):cmd+=['--audio']
  if any(s in case for s in ('streaming-camera','border-roam','ui-aim','underwater-sky','integration-display','player-ready','compass')):cmd+=['--draw']
  r=subprocess.run(cmd,cwd=ROOT,capture_output=True,text=True)
  for line in r.stdout.splitlines():
   if line.startswith('{'):
    result=json.loads(line);break
  else:result=dict(case=case,passed=False,harnessError=(r.stdout+r.stderr)[-3000:])
  return result
 with ThreadPoolExecutor(max_workers=1 if args.group=='streaming' else 4) as pool:
  for r in pool.map(run,cases):
   results.append(r)
   print(('PASS' if r['passed'] else 'FAIL')+' '+r['case']+' · '+str(r.get('expectPass',0))+' assertions',flush=True)
   (out/(args.group+'-'+stamp+'.json')).write_text(json.dumps(dict(group=args.group,executable=str(args.exe),
      executableSha256=hashlib.sha256(args.exe.read_bytes()).hexdigest(),results=results),indent=2)+'\n')
 print(json.dumps(dict(group=args.group,clean=sum(r['passed'] for r in results),total=len(results),
  assertions=sum(r.get('expectPass',0) for r in results),failed=[r['case'] for r in results if not r['passed']])))
 return 0 if all(r['passed'] for r in results) else 1

if __name__=='__main__':raise SystemExit(main())
