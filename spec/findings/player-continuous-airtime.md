# Continuous player airtime between monitor probes

## Sampling error

The player fall monitor updated its airtime counter only at the one-second
actor probes. If each probe saw air, short ground contacts between probes were
lost. Three separate airborne intervals could therefore produce a report of
three continuous seconds in the air. The Ilunibi descent warning is intermittent
across full and focused replays, making probe timing relevant to its diagnosis.

A synthetic fixture proves the counter error without game data. Ground contacts
occur between every pair of one-second probes, and no airborne interval lasts a
second. The preceding implementation nevertheless reports a three-second fall
and fails the continuous-airtime assertion. Evidence:
`build/player-airtime-before.log` and `build/player-airtime-before-game.log`.

## Correction and controls

The counter now observes player state every frame. A ground contact or existing
exemption resets its elapsed time immediately. The expensive actor and floor
probes remain on their one-second cadence. The genuine-fall threshold remains
three seconds, and missing all floor support still reports without waiting for
that threshold. Player physics, navigation input, route coordinates and monitor
exemptions are unchanged.

`tools/test/test-player-airtime.ps1` passes **9 checks**. Intermittent airborne
states produce no warning, a continuous fall still warns, landing resets the
state between probes, levitation/swimming reset elapsed time, and missing all
floor support still warns promptly. The runner requires both genuine-control
warnings. Evidence: `build/player-airtime-public-runner.log` and
`build/native/player-airtime-unit/sd/3ds/mw3ds/log.txt`.

The actual Ilunibi checkpoint route also reproduces the old warning. Thirty
native runs add delays from 0 to 29/30 seconds before the descent. The old
counter reports a fall at delays 20/30, 21/30 and 22/30 seconds. The first and
last warning positions and velocities exactly match the two full CIA reports:

| Delay | Old reported XYZ | Old VZ |
| --- | --- | --- |
| 20/30 s | 4118, 4280, 670 | -355 |
| 21/30 s | 4147, 4326, 681 | -334 |
| 22/30 s | 4177, 4372, 693 | -313 |

All **30 corrected runs pass** their cell expectation with zero driver failures,
monitor warnings or load/save errors. The public Ilunibi case now includes the
20/30-second wait. Evidence: `build/ilunibi-airtime-phases-before.log`,
`build/ilunibi-airtime-phases-after.log` and their per-phase logs/results under
the matching `build/ilunibi-airtime-phases-before/` and `-after/` folders.

The same aligned case reproduces the old warning in the actual preceding CIA
program: **1/1 expectation passes**, but the strict result fails on the fall
monitor at **4118, 4280, 670**, VZ **-355**, with no driver/load/save failures.
Evidence: `build/ilunibi-airtime-before-azahar.log`,
`build/ilunibi-airtime-before-game.log` and
`build/ilunibi-airtime-before-engine.log`. The corrected CIA comparison passes
**1/1** strictly, with zero driver failures, monitor warnings, load/save errors
or emulator faults. Its cell expectation and completed input sequence are in
`build/ilunibi-airtime-after-game.log`; the wrapper and engine evidence are
`build/ilunibi-airtime-after-azahar.log` and
`build/ilunibi-airtime-after-engine.log`.

## Current verification scope

The updated CIA builds successfully: `build/player-airtime-cia-build.log`.
Its immutable archive is `build/player-airtime-preview.cia`, SHA-256
`7d82cf1f4767296c2854ed2f019215a41dfdf7ce94a4412292b96bf2c51362ed`.
Its immutable program is `build/player-airtime-preview.cxi`, SHA-256
`705bcf98f018225f1be6ed25a532e09d25fdc806093633005ed98c3cd7262936`.
The exact CIA's full modular replay finishes **193/193** story expectations with
zero driver/load/save failures or emulator faults, no player-fall reports and no
memory reports. Its final input, save and frame complete. The strict result
still fails on one cliff racer reported 37 units below terrain at
40659, 59154, 7743 near Red Mountain. This remaining creature placement/collision
observation is not resolved by the airtime correction. Evidence:
`build/player-airtime-full-main-azahar.log`,
`build/player-airtime-full-main-game.log` and
`build/player-airtime-full-main-engine.log`. The updated native main route passes
**193/193**, with system fonts disabled and zero driver, monitor, load or save
errors: `build/player-airtime-full-main-native.log`.

The same CIA program also passes **18/18** load/save checks against the actual
existing SD data and an isolated copy of the owner's current save. Fourteen
identity/stat fields, all 28 inventory IDs and the journal entry survive the
round trip. The original SD save's SHA-256 remains unchanged. The final frame
and save complete, with zero warnings/errors or emulator faults. Evidence:
`build/gameplay-preview-card-save-azahar.log`, its archived game/engine logs
and `build/gameplay-preview-card-save-result.json`. This verifies compatibility
with that existing preview profile, not physical installation or testing.

The fixture, phase comparisons and full replay verify the counter correction
without changing player physics or suppressing genuine-fall controls. The full
updated CIA route is not strictly clean because of the cliff-racer report.
Full GOTY, general Lua/mod and physical New 3DS verification remain open.

## Private SD preview

The tested private HOME CIA is now on the owner's existing compatible SD profile
as `cias/MW3DS-Gameplay-Preview-20261015.cia` and the generic GOTY preview name.
Both match the archive SHA-256 above. `sync-sd.ps1 -Preview -VerifyAll` verifies
all 331 overlay files. Existing world/audio/texture assets are preserved; the
full modular development pack remains gated. The previous installer, overlay
and application files are backed up, and the original save hash is unchanged.
The partial-preview receipt explicitly retains the cliff-racer warning and the
remaining GOTY/Lua/physical limits. Evidence:
`build/gameplay-preview-deploy-20261015/result.json` and
`build/gameplay-preview-compatible-sd-sync.log`. Copying is not installation or
physical testing.
