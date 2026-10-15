# Walked smuggling investigation and Skaal introduction

The current public cases continue the accepted actual CIA morale ending with
the same character. Each loads its source once, sets seed 11 and GOD:2 before
LEGIT, and retains inherited test boosts. They add no levels, stat boosts,
items, topics or position changes. Both pass strictly in native and actual ARM
emulation on the current underwater/audio program and compatible data.

## Smugglers: 27 checks per runtime

`goty-main-bloodmoon-walked-smugglers` first asks Carius for a bit of help.
That naturally advances the quest so Saenus can offer assistance. The route
walks the complete General Quarters spiral staircase and ground corridors,
recruits Saenus, learns Zeno's weapons lead, and exits through the northern
fort arch. It walks overland to Gandrung Caverns by the eastern shore.

The companion survives the cave approach. Gualtierus offers his authored
deal; accepting it reaches stage 93 and awards the enchanted axe. The return
walk follows the eastern shore, avoiding the tomb roof and steep wet climbs.
Returning to the fort naturally triggers the attack and stage 100. The route
walks upstairs to Gaea Artoria, who teaches the missing-Captain lead and gives
the Skaal skull. Her branch reaches `BM_CariusGone` 20, rather than Saenus's
alternative stage 25. Saenus ends alive at health 200; Gualtierus is spared.

Evidence: `build/bloodmoon-walked-smugglers-eastern-entry-{native,cia}.log`
and corresponding game/engine logs, the final frame/save, and
`build/bloodmoon-walked-smugglers-full-result.json`. The actual CIA checkpoints
are preserved in `build/bloodmoon-walked-smugglers-full-cia-saves-20261015/`.
The earlier roof-entry route fails in the longer CIA run and is rejected;
the eastern-entry native and CIA logs are the accepted current 27-check pair.

## Skaal Village: 15 checks per runtime

`goty-main-bloodmoon-walked-skaal` starts from that actual CIA ending, walks
down the fort staircase, and follows 113 overland legs to Skaal Village.
Normal doors enter the Greathall and Shaman's Hut. Heart-Fang's naturally
learned dialogue accepts the skull and explains the damaged Oneness. Asking
about the defiled lands teaches the restoration topic. Korst then explains
the Ritual of the Gifts and supplies the Stone Map at `BM_Stones` 50.

Evidence: `build/bloodmoon-walked-skaal-{native,cia}.log` and game/engine logs,
`build/bloodmoon-walked-skaal-result.json`, final frame/save and
`build/bloodmoon-walked-skaal-cia-saves-20261015/`. The final CIA frame is
inspected and shows Korst's map/book dialogue. The Greathall approach uses
the ground at Z 2920, avoiding the door-origin height that consumed flight
charge in an earlier rejected probe.

Both accepted cases end with bounty zero and flight charge 997115 unchanged.
Every expectation passes with zero driver failures, monitor warnings or
load/save errors. The actual CIA final frames and saves complete. Receipts
record program, data, case and source/ending save hashes. These are emulator
routes with a boosted character and survival aid; later Bloodmoon quests and
physical play remain open. No physical SD files or owner saves change.
