# Bloodmoon arrival and natural morale opening

Two public cases continue the actual CIA Clockwork ending character at Tribunal
stage 110. They retain its existing stat boosts and enable the survival aid
before `LEGIT`, with no new stat boosts or levels. After `LEGIT` they use no
position changes, grants or injected topics.

## Arrival: 11 checks in each runtime

`goty-main-bloodmoon-walked-arrival` uses the connected Temple/palace doors,
Effe-Tei's naturally offered transport to Vvardenfell, the east exit of
Ebonheart's Grand Council Chambers, then normal paid boat services through Hla
Oad, Gnaar Mok and Khuul to Fort Frostmoth. Gold decreases for transport and
the inherited flight-item charge remains 997115. Both native and the actual
CIA pass **11/11 strictly** with no warnings/errors; the CIA final frame/save
complete.

Evidence: `build/bloodmoon-walked-transport-east-exit-native.log` and
`-native-game.log`; `build/bloodmoon-walked-arrival-azahar.log`, its game/engine
logs, final frame/save and `build/bloodmoon-walked-arrival-cia-saves-20261015/`.
The initial west-exit navigation probe failed and does not count.

## Morale opening: 7 checks in each runtime

`goty-main-bloodmoon-walked-morale-start` continues the actual arrival through
General Quarters to Carius' Chambers. The naturally offered Fort Frostmoth,
edgy, disturbing trends and morale topics reach `BM_Morale` 20, while
`BM_Smugglers` remains zero. The flight-item charge stays unchanged. Native and
the actual CIA pass **7/7 strictly**; the CIA final frame/save complete.

Evidence: `build/bloodmoon-walked-carius-morale-native.log` and
`-native-game.log`; `build/bloodmoon-walked-morale-start-azahar.log`, its
game/engine logs, final frame/save and
`build/bloodmoon-walked-morale-start-cia-saves-20261015/`.
`build/bloodmoon-walked-opening-result.json` records both case hashes/results.

These **18 checks per runtime** establish the connected arrival and quest
opening. The later 33-check morale case below completes the investigation and
reward; subsequent Bloodmoon main quests remain open. The first guard investigation probe fails because the guard refuses
conversation without a drink; it does not establish a game defect. Earlier
legacy cases that inject topics are not evidence for this route. No physical
SD files or owner saves changed; physical and PC-link verification remain open.

## Completed morale investigation: 33 checks in each runtime

`goty-main-bloodmoon-walked-morale` continues the actual CIA opening at stage 20.
The character uses Basks-in-the-Sun's boat to Khuul, walks the coastal approach
with two normal jumps over rises, takes Seldus Nerendus' silt strider to
Ald-ruhn, and buys one Flin from Boderi Farano at Ald Skar Inn. It checks the
fare, purchase and item count, then returns through the paid services. No
new boosts, levels, grants, position changes or injected topics are used.

The guard accepts the bought drink and naturally explains the dry fort. Carius
and the guard teach the priest's involvement, and Antonius' dry-fort choice
teaches the missing shipments topic. The carried grandmaster lockpick opens
his actual locked desk. Opening it reveals the stash without taking its liquor.
The witnessed lockpick incurs five gold of bounty; the ordinary guard dialogue
pays that fine. The case uses the Armory's ground exit and walks the spiral
stairs to Carius, avoiding the roof exit and stacked-floor navigation shortcuts.

Confronting Antonius and reporting him completes `BM_Morale` 100. The case
checks the three cure-common-disease potions and silver sparkblade reward.
Carius' naturally offered Fort business and weapons topics then start
`BM_Smugglers` 10. Bounty ends at zero, and flight-item charge stays 997115.

The case passes **33/33 strictly in native and actual CIA**, with no driver
failures, monitor warnings, load/save errors, navigation warps, crosshair
fallbacks or emulator faults. The CIA final frame/save complete. Native
evidence: `build/bloodmoon-walked-morale-full-spiral-stairs-native.log` and
`-native-game.log`. CIA evidence: `build/bloodmoon-walked-morale-full-azahar.log`,
`-game.log`, `-engine.log`, `-final.bmp`, `-final-save.json`, `-result.json` and
`build/bloodmoon-walked-morale-full-cia-saves-20261015/`. The executable inputs
match; only explanatory comments were added before the CIA replay. This uses
the ramp-corrected private program described in
`player-grounded-ramp-substeps.md`, with the unchanged existing-profile
Clockwork candidate. No SD files or owner saves changed.

Earlier straight Khuul and incomplete stair probes are rejected because they
report a fall or consume the inherited flight item. The initial desk-looting
probe also incurs a theft bounty; it is not the accepted route. The accepted
case buys the drink and only opens the desk for proof.
