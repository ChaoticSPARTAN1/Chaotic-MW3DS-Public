# October 15 combat and animated-rock SD preview

The latest tested private HOME CIA and compatible data update are on the
owner's existing SD card. This is a **partial preview**, not a verified full
release or an installation on the physical device.

Install `cias/MW3DS-Combat-Rocks-Preview-20261015.cia` with FBI. It reads back with SHA-256
`86e382199f19eb895653df4a870042f01cde33641dd12a574adaa5bb44b26bcb`.
At the owner's request, this is now the only MW3DS installer on the card.
Eight older/duplicate MW3DS installers, including the generic alias, are
hash-verified in `build/sd-installer-archive-20261015/` before removal from SD.
Other applications and the existing save are preserved. Future `sync-sd.ps1`
updates use one stable filename, `cias/MW3DS-Latest.cia`, and archive older
installers on the PC after verification. Matching uses the application title
ID, `000400000F3D5000`; installing over the preceding HOME version replaces it.

## Included update

The program includes the idle flyer/floor, continuous airtime and resource
ownership fixes, plus recovery from a physically blocked nonempty combat route.
Scripted object animations now move their matching collision and preserve
saved poses. The existing SD profile receives eight matching assets for both
collapsed-rock barriers: two cells' geometry, actor placements and reference
metadata, one object animation library and one additional skeleton.

The game profile, actor table, existing actor libraries, original HOME artwork
and title music retain their existing contents. Before staging, both cells'
reference identities, ownership, locks, destinations and actor indices match
the existing profile. Existing dependency files match their decoded bytes;
all 91 required texture names exist. The staged full candidate checks all
12,123 actor references without an identity mismatch.

The exact CIA against an isolated copy of the updated SD data passes:

- **18/18** owner-save load/save checks, preserving 14 identity/stat fields,
  all 28 inventory IDs and the journal.
- **13/13** Forge animation, passage and saved/untouched-state checks.
- **8/8** second charge, animated Walker barrier and normal Norenen-dur entry.

All three CIA runs finish the final frame/save, with zero driver failures,
monitor warnings, load/save errors, navigation warps, crosshair fallbacks or
emulator faults. These results add to the current native main route's 193
checks and the connected development-pack weather/blade cases' 166 CIA checks.
The quest cases retain inherited test boosts and survival aid.

## Backup and deployment evidence

`build/stalled-path-sd-deploy-20261015/` contains the previous generic installer,
all application save/settings/log files, the overwritten data files, their
hash manifest, the previous and current preview receipts, and `result.json`.
The existing SD save is byte-identical before and after copying. No application
save or settings file is overwritten.

The proper partial-preview gate, `sync-sd.ps1 -Preview -VerifyAll`, verifies all
**10 overlay files**: the eight assets plus the identical game profile and
title music required by the gate. The full modular development pack retains
its incomplete marker and is not copied.

Local evidence:

- `build/stalled-path-compatible-sd-sync.log`.
- `build/stalled-path-sd-owner-save-azahar.log`, `-game.log`, `-engine.log`.
- `build/stalled-path-sd-forge-azahar.log`, `-game.log`, `-engine.log`.
- `build/stalled-path-sd-norenen-azahar.log`, `-game.log`, `-engine.log`.
- `build/stalled-path-sd-actor-identities.log`.
- `build/stalled-path-sd-deploy-20261015/owner-save-result.json`,
  `backup-manifest.json`, `asset-manifest.json` and `result.json`.

## Remaining verification

The current full main-story CIA replay now passes **193/193 strictly**, with
zero driver failures, monitor warnings, load/save errors or emulator faults
and a completed final frame/save (`build/stalled-path-full-main-azahar.log`,
`-game.log`, `-engine.log`). The preceding flyer-corrected
full replay completes 193 story checks but raises one retained-memory warning
at Urshilaku Camp. The connected Tar/lit-blade route now passes 36 checks in
native and the CIA. Four subsequent Clockwork checkpoint cases pass 56 checks
in each runtime through Azura's final stage 110, using additional Clockwork
animation assets that are local and **not included on this SD preview**. See
`tribunal-walked-trueflame.md` and `tribunal-walked-clockwork.md`. Broader mod/Lua
compatibility and other AI observations remain open. Physical New
3DS installation, performance, audio and Morrowind/Halo PC-link verification
are still required. Inactive Gridmap and Money Generator sources remain off.
