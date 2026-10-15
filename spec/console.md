# Player console coverage

The 3DS console accepts typed commands through the system keyboard. The target is the
Morrowind, Tribunal and Bloodmoon MWScript console first, followed by OpenMW's Lua
console modes. `help`, `help 2`, `help 3` and `help <prefix>` are available in-game.

## Completion criteria

1. Every GOTY MWScript command in `tools/convert/mwscript.py` that makes sense in a
   live game has a working console path. For commands dependent on a PC-only renderer,
   debugger, editor, or Lua runtime, either provide a 3DS equivalent or show a clear
   unsupported message explaining the missing engine feature.
2. Commands accept the established case-insensitive names, aliases, quoted IDs and
   `reference->Command` form. Required arguments and reference types are checked;
   invalid commands never report success or silently mutate an unintended object.
3. Quest, inventory, actor, movement, weather, map, camera and debug commands are
   tested on the converted GOTY data. Changes that affect a save survive save/load.
4. The system keyboard, command history, scrollable results, help search and error
   messages are usable on a physical New 3DS.
5. OpenMW Lua modes (`lua player`, `luag`, `luas`, `luam`) require an actual Lua runtime
   and API bindings. A parser that merely accepts these words does not count.

`python tools/test/console_audit.py` compares implemented command names with the
local OpenMW-derived MWScript catalog. It separates implemented commands from
PC renderer/debugger commands that give an explicit 3DS limitation message.
It audits names only; the tests and physical run establish behavior.
`--require-complete` is the name coverage gate. The latest audit recognizes all
298 catalog names: 276 routed in MW3DS and 22 PC-only debugger or renderer
commands with an explicit limitation message. This does not establish behavior
parity or physical 3DS usability, so full console coverage must not be claimed.

`python tools/test/generate_console_arity.py` refreshes the checked-in minimum,
maximum, and numeric argument tables from that catalog. The console rejects calls
with too few or too many positional arguments or invalid required numbers;
optional forms and target types still need command-specific checks. Local commands
also reject extra values, unintended targets, and unclosed quotes where applicable.
Placement commands check that the actor or item exists and can be placed;
`PlaceAtPC` and `PlaceAtMe` also check count, distance, and direction, while
`PlaceItemCell` checks the destination cell. `StartCombat` checks for a
different living actor in the current cell or the player before reporting success.

The reference command registration is in
[OpenMW's `extensions0.cpp`](https://github.com/OpenMW/openmw/blob/master/components/compiler/extensions0.cpp).
OpenMW's own [console implementation](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwgui/console.cpp)
compiles MWScript lines and sends `lua` commands to its Lua manager. MW3DS uses a
simpler one-line MWScript parser. On Azahar and 3DS, `luap`, `luag`, `luas`, `luam`
and `lua player|global|selected|menu` switch the console to persistent LuaJIT
states for those four contexts; `mwscript` or `lua off` returns to MWScript.
`luas` requires an object aimed at before opening the menu. Each Lua state has
an 8 MiB memory limit, with 32 MiB shared across states and scripts, plus an
instruction limit. Lua console results, `print`, syntax errors and runtime errors
appear in the scrollable console. The native test build has no Lua VM.

The Lua modes currently share the experimental host's narrow API:
`openmw.core.getRealTime`, `openmw.core.getGameTime`,
`openmw.core.getSimulationTime`, `openmw.core.getSimulationTimeScale`,
`openmw.core.getGameTimeScale`,
`openmw.core.getGMST`, `openmw.core.isWorldPaused`,
`openmw.ui.showMessage`, `openmw.menu.getState` in menu context, and a read-only
`openmw.self` view in player and
selected-object contexts. That view exposes `recordId`, current position and
cell, scale, count, enabled state, and validity checks; it is not the full
OpenMW GameObject API. `openmw.async` supports unsavable simulation and game
timers with bounded pending callbacks; timers wait while the world is paused
and are discarded when a session reloads. Reliable saved timers, callbacks,
script events, save/load handlers and most OpenMW API
packages remain unsupported. Original OpenMW Lua mods therefore remain
disabled pending API and lifecycle work; these console modes establish real
Lua execution, not OpenMW compatibility.

`GetArmorType` currently reads the player's equipped armor. NPC equipment is not
tracked with the same per-slot state, so explicit NPC results still need engine
work before that command reaches full parity.

`GetMasserPhase` and `GetSecundaPhase` use the same phase calculation as the 3DS sky.
`Get/Set/ModPCVisionBonus` change the saved base Night Eye magnitude used by the
lighting calculation. `RemoveEffects` and `RemoveSpellEffects` purge timed effects
from the player or an actor, reversing temporary stat changes; actor effects are
still transient in this engine and are not saved. These commands have native GOTY
cases for the queries, save/load, player cleanup and actor cleanup.

`AddToLevCreature`, `AddToLevItem`, `RemoveFromLevCreature` and `RemoveFromLevItem`
edit future leveled picks and save the changed entries. Console input checks list kind,
entry ID, level and duplicate entries; removal level `-1` removes every matching ID,
as in OpenMW. Existing spawns and container contents are not rerolled.

`HitAttemptOnMe` remembers the last weapon swung at an actor, including misses, and
clears a matching event when queried. `RepairedOnMe` returns zero, matching OpenMW's
handling of the broken vanilla event. `BC` and `BetaComment` write the player
location, optional note, and selected reference details to the local log.
`ResetActors` and `RA` return loaded, original NPCs and creatures to their placed
positions and rotations. Spawned actors and actors moved into another cell are
left where they are.

`ToggleAI` / `TAI` pauses NPC and creature decisions while active effects and
gravity continue. `ToggleScripts` pauses MWScript updates. `ToggleSky` / `TS`,
`ToggleWater` / `TWA`, and `ToggleWorld` / `TW` control the corresponding 3DS
render passes for the current session. The water switch hides converted water
planes; distant terrain has a baked sea color and remains visible.
