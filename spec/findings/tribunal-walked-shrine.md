# Walked Shrine of the Dead escort

`goty-main-tribunal-walked-shrine` continues the actual CIA goblin-quest ending
character. Fedris and Gavas supply the assignment through their authored
dialogue. The route follows real doors through Hall of Ministry, Basement,
Temple Sewers, Temple Sewers East, Temple Gardens and Temple Shrine.

It clears Black Dart Draren, the garden defenders and the five shrine liches
before collecting Urvel. The priest then walks through the same doors, performs
the ritual at the authored lower approach, and returns alive to Gavas. The case
checks his survival, distance, the final journal stage and the blessed spear.
The inherited test boosts and player survival aid remain; this is not proof of
unboosted combat balance. After `LEGIT` there are no position changes, item
grants, topic injections or navigation warps.

## Voiced reply and following

The first emulator attempt passed the assignment and dungeon-clearing checks,
then timed out at the first departure door after recruiting Urvel. He remained
behind in the office. The native frontend's default audio stub had hidden this
handoff: it treats a spoken line as already finished.

The corrected route lets Urvel's voiced reply finish while the leader is still
nearby, then waits one second before leaving. This gives his ordinary following
package a chance to see and activate on the leader after the talking pause.
The game code, voice playback and following rules are unchanged. This is a real
wait, not a forced activation or follower relocation.

The updated public case passes **38/38 strictly in native and Azahar**, with
zero driver failures, monitor warnings, load/save errors, navigation warps,
crosshair misses or emulator faults. Its final frame and save complete. Evidence:

- `build/tribunal-walked-shrine-native.log` and `-native-game.log`
- `build/tribunal-walked-shrine-voice-wait-azahar.log`
- `build/tribunal-walked-shrine-voice-wait-game.log` and `-engine.log`
- `build/tribunal-walked-shrine-azahar.log` and `-game.log` (preceding failure)

## Remaining observations

An earlier uncleared return produced friendly fire when the driver fought
Draren with Urvel between them. Clearing this ambusher before the escort avoids
that situation without disabling friendly fire. Another early route reported
a stationary skeleton champion in Temple Gardens; explicitly fighting the
garden defenders before fetching Urvel produces the clean escort result. That
does not establish a repair for the separate creature chase behavior. A direct
Rat_plague combat probe also timed out and still needs diagnosis. These private
investigation logs are preserved under `build/tribunal-walked-shrine-*`.

The rest of Tribunal, natural combat difficulty, full GOTY and physical New 3DS
verification remain open. General Lua compatibility is a separate open task.
