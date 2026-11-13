"""Independently compare a converter output with a real engine's next save."""
import argparse
import collections
import json
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'convert'))
from openmw_import import Pack, read_json, save_json

def check(before,after,baseline=None):
    for save in (before,after):
        save['refs']=list(save.get('refs',[]));save['scripts']=list(save.get('scripts',[]))
        for entry in save.get('cell_states',[]):
            cell=json.loads(entry['state']);save['refs']+=cell.get('refs',[]);save['scripts']+=cell.get('scripts',[])
    results={}
    for key in ('journal','journal_index','faction_ranks','faction_rep','dead_counts','stolen','stolen_from','topic_log','corprus_gains','mark'):
        results[key]=before.get(key)==after.get(key)
    results['finishedQuests']=set(before.get('quests_finished',[]))==set(after.get('quests_finished',[]))
    results['learnedSpells']=set(before['stats']['spells'])==set(after['stats']['spells'])
    for key in ('name','race','class','female','birthsign','level','attr_bonus','skill_bonus','attr_damage','skill_damage','skill_level_start'):
        results['player:'+key]=before['stats'].get(key)==after['stats'].get(key)
    def stacks(save):
        return collections.Counter((i['id'],i['count'],i.get('equipped',0),i.get('condition',-1),i.get('soul',''),round(i.get('charge',-1),3)) for i in save['inventory'])
    results['inventoryStacks']=stacks(before)==stacks(after)
    supplements={i['id']:i for i in after.get('imported_objects',[])}
    results['supplementalStats']=all(all(supplements.get(i['id'],{}).get(k)==v for k,v in i.items()) for i in before.get('imported_objects',[]))
    made={s['id']:s for s in after.get('made_spells',[])}
    results['learnedCustomSpells']=all(made.get(s['id'])==s for s in before.get('made_spells',[]) if s['id'] in before['stats']['spells'])
    refs={(r['c'],r['i']):r for r in after['refs']}
    missing=[];changed=[];contents_changed=[];pruned=0
    def contents(rows):
        return collections.Counter((r[0],r[1],r[2] if len(r)>2 else -1,r[3] if len(r)>3 else '',round(r[4] if len(r)>4 else -1,3)) for r in rows)
    for r in before['refs']:
        got=refs.get((r['c'],r['i']))
        if got is None:
            lock=0
            if baseline:
                original=baseline.refs(r['c'])
                if r['i']<len(original) and original[r['i']]['id']==r['id']:lock=original[r['i']].get('lock',0)
            if set(r)<=set(('c','i','id','enabled','taken','lock','disarmed')) and r['enabled']==1 and not any(r[k] for k in ('taken','disarmed')) and r['lock']==lock:
                pruned+=1 # Native writer omits references equal to the content baseline.
            else:missing.append(dict(c=r['c'],i=r['i'],id=r['id']))
        elif any(got.get(k,0)!=r.get(k,0) for k in ('taken','enabled','dead','lock','disarmed')):
            changed.append(dict(c=r['c'],i=r['i'],id=r['id']))
        if got is not None and 'contents' in r and contents(r['contents'])!=contents(got.get('contents',[])):
            contents_changed.append(dict(c=r['c'],i=r['i'],id=r['id']))
    results['persistentReferenceFlags']=not missing and not changed
    results['containerContents']=not contents_changed
    return dict(passed=all(results.values()),checks=results,prunedUnchangedReferences=pruned,
                missingPersistentReferences=missing,changedPersistentFlags=changed,
                changedContents=contents_changed,
                sourceReferences=len(before['refs']),roundtripReferences=len(after['refs']),
                note='Verifies listed state only. Runtime scripts, derived stats, rendering, Lua API compatibility and hardware behavior require separate checks.')

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--conversion',type=Path,required=True)
    p.add_argument('--roundtrip',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--data',type=Path,required=True,help='Same converted pack, to verify omitted unchanged locks against their actual baseline')
    args=p.parse_args();result=check(read_json(args.conversion/'converted-inspection.json'),read_json(args.roundtrip),Pack(args.data))
    save_json(args.out,result);print(json.dumps(result));return 0 if result['passed'] else 1

if __name__=='__main__':raise SystemExit(main())
