# Connected Mazed Band and Plaza investigation

The walked Shrine ending character now continues through Barilzar's Mazed Band
and the Plaza attack/Bamz investigation using actual doors, dialogue, combat
and looting. The two public cases are:

- `goty-main-tribunal-walked-mazed`: **19/19 strictly in native and Azahar**.
- `goty-main-tribunal-walked-plaza-bamz`: **23/23 strictly in native and Azahar**.

Each continues the preceding actual CIA ending save. The character retains the
earlier test boosts and survival aid; these results establish connected quest
flow and navigation, not ordinary combat balance. After `LEGIT`, neither case
uses position changes, item grants, topic injections or navigation warps.

## Mazed Band

Gavas and Fedris supply the assignment through their normal dialogue. The
player walks through the temple basement and Temple Sewers to the Abandoned
Crypt, kills Barilzar, loots his ring, returns to Gavas and enters the High
Chapel through its real door. Almalexia receives the ring. Checks cover the
intervening cells, journal stages 10/20/70/90/100, ring possession after looting
and its removal on handover. The crypt is reached directly from Temple Sewers;
Temple Sewers West is not part of this route.

## Plaza and Bamz investigation

The character waits through the ordinary 24-hour rest/wait action. The authored
next-day attack trigger sets `fabattack`; no artificial calendar advancement is
used. Actual doors lead through Reception, Temple Courtyard and Royal Palace
Courtyard to Plaza Brindisi Dorom. The player fights the eight attack fabricants,
reports to Fedris, receives the investigation, enters Hearthfire Hall through
the Plaza ladder and returns along the same connected route to report.

Checks cover the attack globals, attack and investigation journal stages,
all traversed cells and the completed report at `TR_Bamz` 105.

## Evidence and limits

Both CIA runs use the program extracted from `build/idle-flyer-preview.cia`,
SHA-256 `4403d028e1e1f38f5b7d472b57c2a02e5a6b00a26260e71e16650a53b8d4146e`.
There are zero driver failures, monitor warnings, load/save errors, navigation
warps, crosshair misses or emulator faults. Both finish their input, final
frame and save. Local evidence:

- `build/tribunal-walked-mazed-probe-native.log` and `-native-game.log`
- `build/tribunal-walked-mazed-azahar.log`, `-game.log` and `-engine.log`
- `build/tribunal-walked-plaza-bamz-native.log` and `-native-game.log`
- `build/tribunal-walked-plaza-bamz-azahar.log`, `-game.log` and `-engine.log`

The weather machine route, later Tribunal quests, natural combat difficulty,
full GOTY and physical New 3DS verification remain open. The SD installer still
contains the preceding airtime preview; these runs do not update the card.
