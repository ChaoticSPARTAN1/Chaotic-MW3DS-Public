# Actor support across exterior cell boundaries

An NPC can walk across its owning cell's boundary. Gravity already waits when
nearby support geometry has not loaded, but that check skipped the cell directly
under the actor's feet. The owner can be live while that different cell is still
loading. A lower overlapping surface then starts a fall before the real floor
arrives.

The guard now checks the under-foot grid cell before its existing eight-neighbor
checks. It uses the same existing large-drop admission rule. It does not move an
actor back to a spawn position or repair an already damaged save.

## Reproduction and verification

`tools/test/test-actor-cross-border-floor.ps1` links the real engine gravity code.
Its fixture covers all four boundaries at positive and negative grid coordinates.
The old program fails the first waiting assertion, falling from 1054 toward -95.
The correction passes 64 checks: wait for support, resume when it arrives, and
still fall and take normal damage when a loaded platform is actually removed.
The existing idle-flyer floor fixture also passes all 12 checks.

`tools/test/cases/player-danso-temple-streaming.txt` starts from the actual ARM
B4 pre-fall checkpoint and recreates the east-to-west St. Olms approach using the
carried flight item. There are no item grants, quest edits or position warps.
The source places Danso at (32757.844, -99510.953, 1054.035), just west of his
owning cell `ext_4_m13`, over the later-loaded southwest diagonal cell.

- Baseline ARM `41b6d6b2`: Danso falls to -95; elevation and dialogue assertions
  fail, with one legitimate activation failure. The strict result fails.
- Fixed ARM `83d68fa2`: Danso remains at 1054.04 and can be activated normally.
  All four expectations pass with no driver, monitor, load or save failures.
- Fixed native program: main quest 193 and Tribunal 369 expectations pass
  strictly. Full fixed-program ARM main replay remains a separate gate.

Evidence: `build/actor-cross-border-floor-{before,after}.log`,
`build/actor-cross-border-floor-flyer-regression.log`,
`build/danso-temple-streaming-{before,after}-cia{,-game,-engine}.log`,
`build/actor-floor-{main193,tribunal369}-native{,-game}.log`.
The original source is archived in `build/danso-arm-fall-evidence-20261015/`;
its B4 SHA256 is `0955f1fc22ec2c22e53bada0ef98cbd5afcf1fc6239925ec1b628067de8b6633`.

## Device test deployment

The fixed installer was copied to the FAT32 3DS card at
`J:/cias/MW3DS-Latest.cia` on October 15, 2026. All 214 overlay files were
verified byte for byte; none needed replacement. All 82 existing non-data app
files were backed up and verified unchanged, including saves and settings.
One Morrowind installer remains; unrelated titles were preserved. The SD write
cache was flushed. Details: `build/latest-sd-deployment.json`.

CIA SHA256: `80f2e3a81d06985a2860b08c5559cc190d65c238f8a34c41197f245085df95d3`.
CXI SHA256: `83d68fa2072e94a79799c2801a77b51c1c0327b1bff3536c51a4f9de1a5be8c6`.
The title ID remains `000400000F3D5000`, version 2. Packaged HOME audio matches
the verified non-silent 2.9-second theme clip. Physical playback and broader
storyline/mod certification remain open.

The longer actual ARM main-quest replay of this deployed program subsequently
passes all 194 expectations strictly, including the saved Quick casting
default: no driver failures, monitor warnings, load errors or save errors.
Evidence: `build/actor-floor-main194-cia{,-game,-engine}.log`. This verifies
that program's complete main route; later programs have their own gates.
