# OpenMW save import (private development preview)

This is a one-way PC conversion into a separate MW3DS save slot. It does not
rename an `.omwsave` to `.ess`, synchronize saves, or execute OpenMW Lua.
Original Morrowind `.ess` and OpenMW `.omwsave` have different state formats.

## Convert

Use the same converted game pack and source masters/plugins used for that pack:

```powershell
python tools/convert/openmw_import.py 'copy-of-save.omwsave' `
  --data 'path/to/converted/data' `
  --source-dir 'path/to/owned/Data Files' `
  --out 'new-private-output-folder'
```

The output folder must be new. Exit 0 means static conversion passed; exit 2
means review blockers in `audit.json`. A successful conversion is not a claim
that the save is fully compatible or that device testing passed.

Outputs:

- `source.omwsave`: byte-for-byte backup with a verified SHA-256.
- `3ds/mw3ds/saves/openmw_<source-hash-prefix>.json` and its `.meta`: a separate
  save slot. It never replaces the main autosave or another differently sourced
  import. Check for an existing same-source slot before manually copying.
- `audit.json`: content order, missing data, reference mapping, Lua dependencies,
  warnings and independent validation gates.
- `lua-state-sidecar.json`: inert decoded values, original serialized bytes and
  timer payloads for later adapters. The exact source backup retains all records.
- `expected-player.json` and `converted-inspection.json`: private diagnostics.

Keep personal saves, diagnostics, owned masters, game assets and DSP firmware
out of Git. No step installs a title, writes to a physical SD card or contacts
GitHub. Source files are opened read-only.

## Supported snapshot

The adapter accepts OpenMW save FORM 27–34; the development fixture is FORM 34.
Other versions fail closed. Format numbers are not OpenMW release numbers.
Source content strings currently need UTF-8/ASCII; a legacy non-English source
master may require an encoding adapter. This is not a universal OpenMW importer.

Mapped state includes character creation/custom class, level and base stats,
damage/progress, inventory wear/souls/charge/equipment, known and player-made
spells, native potions, temporary effects, residual permanent attribute gains,
Mark, factions, bounty, stolen ownership, journal/quest stages/completion,
dialogue history, globals, kill counts, visited map cells, carried/object/global
MWScript locals, containers, moved items, levelled creature picks and applicable
world reference flags/positions. Source master indices include `.omwscripts`;
those indices are not mistaken for the converted pack's plugin indices.

World references are matched through their original master placement. A moved
save position is never used to guess identity. Ambiguous or unmapped references,
missing required records and content order differences block static readiness.
Matching plugin names/order does not prove identical plugin versions: OpenMW's
header does not provide a cryptographic identity for every source file.

Up to 64 missing, non-scripted and non-enchanted tools/weapons/clothing records
can carry exact source gameplay stats while borrowing same-type/subtype artwork.
The audit identifies each visual substitution. Unsupported records stay blockers.
Arbitrary player-created enchanted items/dynamic actors need additional adapters.
Active Corprus imports are blocked until its daily schedule is mapped; cured
Corprus permanent gains are preserved through the existing native mechanism.

## Large saves and rollback

Imported snapshots use save **version 2**: unloaded cell snapshots remain JSON
strings rather than one enormous CJSON tree. The engine reads cells as needed
and keeps this layout on subsequent saves. Large temporary inflate buffers use
the existing linear-memory path. An explicit empty container snapshot remains
authoritative, preventing it from being discarded and later rerolled.

Existing version 1 saves still load and continue to write version 1. Older
builds reject version 2; use the preserved source `.omwsave` or the checkpoint's
original version 1 saves to roll back. Do not overwrite current saves with old
copies. Installing an older CIA can also require rebuilding that checkpoint at
a higher title version because the updater rejects downgrades.

The music read scratch buffer is static instead of consuming 8 KiB of the main
stack during nested loading. An unreadable selected save now returns a load
failure instead of silently starting a replacement character.

## Lua compatibility and remaining differences

Staged `.omwscripts` sources do not establish a working OpenMW runtime API.
The importer never runs them or feeds serialized OpenMW userdata into LuaJIT.

| Dependency | Native coverage | Remaining state work |
| --- | --- | --- |
| Perfectionist | Current-level starting skills imported; native skill/history UI | OpenMW widget preferences |
| Completionist | Native quest/checklist; manual completion imported | Lua UI preferences |
| Quest Markers Plus / HUDMarkers | Native quest targets, compass and HUD | Selected Lua target and custom hints |
| Advanced World Map / Tracking | Native map, visited cells and tracking | Lua location lists/custom notes and original fog textures |
| ProximityTool / Simple Exit Detector | Native nearby locations, markers and exit picker | Custom marker state |
| Impact Effects / VoV | Native effects and dialogue audio | Lua callbacks/cache are not replayed |
| LuaPhysicsEngine | Native loose item physics and mapped world flags | Destructible callbacks/timers; cosmetic debris can be omitted with an audit count |
| OpenMW LuaHelper / ZModUtils | Selected native integrations | Arbitrary OpenMW callbacks/APIs |
| OpenMW built-ins | Native controls, camera and mechanics | OpenMW-specific controller/camera UI state |

Priority for further adapters: (1) gameplay-critical destructible and actor
state/timers, (2) custom quest target/location/note state, (3) fog/widget settings.
Original AI package stacks, queued projectiles/events, changed actor base records,
actor stat deltas, faction-reaction overrides and weather transitions are not
fully mapped. Native equipment and ability formulas can change derived maxima
or skill caps. Treat imported saves as on-device test copies, not lossless
cross-engine continuations. Review every warning before staging.

## Verification

```powershell
python tools/test/test_openmw_import.py
python tools/test/run_integration_preview.py openmw-owner-import --data DATA --save test_openmw-owner.sav
python tools/test/check_openmw_roundtrip.py --conversion OUTPUT --data DATA --roundtrip ACTUAL_NEXT_SAVE --out AUDIT
```

The owner fixture case requires the separate private supplied save and is not a
redistributable test asset. Synthetic parser tests contain no game data. Repeat
the load/save/reload and independent state comparison using the packaged ARM
title in a fresh emulator fixture; a desktop-only pass does not prove 3DS memory
fitness. Finally test on physical hardware. Confirm custom encumbrance, Corprus,
camera/streaming, UI and the Guidebook separately. Keep concrete failures in the
private receipt, even after a later candidate passes.

Format reference: OpenMW source commit
`4e718b500ffee6657db90297d7b8a08a57d439bc`, `components/esm3` and
`components/lua/serialization.cpp`. Engine integration retains its existing
licensing and source notices.
