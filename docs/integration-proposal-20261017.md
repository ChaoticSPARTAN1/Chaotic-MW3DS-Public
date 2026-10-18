# Proposed upstream integration — private review

This proposal and the implementation are under review on `integration/upstream-20261017`.
`main` remains the working baseline. Neither repository's visibility changes.
No upstream issue, pull request, release or public site has been submitted.

## Candidate

- Tested source snapshot: `ec4f93b1c6c7c25f5762665e648d6a0186383a3c`.
- Compared upstream: `466a0c6f27df2f936cdd2babdd8f50aaed9eaf76` (0.0.1 prerelease).
- Selective integration; no bulk merge and no converter/data replacement.
- Source-only export. Game data, saves, DSP dumps, banners/audio, credentials,
  local network settings, personal reports and original private history are excluded.
- Original source licenses and notices are retained. This is not legal clearance
  or authorization for public release.

## Adopted upstream work

Adapted monotonic save ordering, joinable watchdog shutdown, measured frame-time
feedback for exterior view distance, conservative static cell-bounds culling,
physical projectile gravity, Display/Look preferences and custom-class creation.
The custom-class changes retain our save envelope and isolated Test storage.

## Our additions retained

- Smooth radial C-stick response, full-speed turns and bounded integrity checks.
- Compact dot reticle, lower minimal swing/charge line, smaller compass/icons.
- Touch inventory scroll rail, controller/touch menus and existing control layouts.
- Ready/sheathe animations, magic-ready hands and optional quick casting.
- Default-enabled overencumbered crawl with an Options switch.
- Uncapped Corprus growth and retained beneficial daily gains after curing.
- Loading artwork and blank lower-screen paper, with all progress information drawn above it.
- GOTY/mod infrastructure, audio fixes, Lua helper APIs and RemotePilot features.

## Streaming/recovery corrections

Load every memory-admitted neighbouring cell behind loading art before revealing
travel/save-load destinations. Prioritize nearby missing geometry while retaining
the same camera-independent 3×3 resident set. Avoid idle allocator scans and futile
reference eviction retries. Unstuck uses the exact cell and validates walkable
floor/body clearance; it refuses an unproven destination.

## Follow-up fixes

Text-only dialogue replaces stale ambient captions. Nested containers resolve a
desk/chest targeting overlap against visible geometry. Test fixtures use valid
floor positions and grounded viewpoints; no direct activation/warp bypass is
accepted. Follower route history is longer. Distant combat diagnostics wait for
the existing recovery window; persistent failures remain failures.

## Results and limits

74/74 native feature, streaming and mod matrix cases pass (554 assertions).
Main quest: 193 checks; Tribunal: 369; Bloodmoon: 362 with no driver, monitor or
load/save failures in the final runs. Corprus cure paths, default crawl/toggles,
compass appearance/restart and follower routes pass targeted checks.

ARM/CIA-content checks cover the memory soak, text-only and voiced captions,
Storage Home round trips, Corprus gains, crawl, compass artwork, the original
character's Mages Guild exit, spear pickups and camera/streaming. DSP firmware
and all fixtures are supplied privately at test time. No firmware or game data
is distributed here. The final installer passed a fresh camera/streaming smoke
after the final diagnostic-only correction. Physical SD/stereo/frame pacing
still needs on-device retesting; this does not certify every original OpenMW
Lua script or every mod quest.

The memory test accounts for owned sound/UI caches, retains its 64 KiB tolerance,
and requires the UI and free-plus-sound sample to plateau on the final four trips.

## Deferred

Translated-data/encoding integration remains deferred at the owner's request.
Also deferred: upstream converter/scriptC replacement, schema-2 migration,
new water/weather/particle assets, GPU skinning/Old3DS/Atom/CardText architecture,
indexed reference caches, complete transparency ordering and automatic gamma.

## Build this isolated review profile

Install the normal documented prerequisites and build with the repository's
Makefile. The review branch packages the separate Test title by default:

```powershell
./tools/build/make-cia.ps1 -NoData
```

The source-only path generates a neutral banner locally. The output is
`build/Chaotic-MW3DS-Integration-Test.cia`; title `000400000F3D5100`, version 4.
It uses mutable storage at `3ds/chaotic-mw3ds-integration` and shares the owner's
installed assets at `3ds/mw3ds/data`. It does not replace the normal HOME title.
The privately tested installer uses the owner's local HOME artwork/audio;
those files and the installer are intentionally absent from this repository.

Copy only that named CIA to the card's `cias` folder and install it with the
usual installer. Legacy `sync-sd.ps1` is disabled on this review branch to avoid
mixing the normal app's deployment path with the isolated Test title.

For native tests, build `tools/test/native/build.py` and pass your own converted
data directory to `tools/test/run_integration_preview.py` or `run_smoke_matrix.py`.
ARM tests additionally take your portable emulator folder and, for audio checks,
your local DSP dump via `--dsp-firmware`. Never commit test inputs or outputs.

## Proposed upstream approach

Upstream currently welcomes issue suggestions and declines PRs. The accompanying
`upstream-feature-request-draft.txt` is a proposal for discussion, not an upstream
submission. Publication/submission requires a separate owner instruction.
The owner can offer the UI, menus, controls and other features as independent
discussion topics while retaining the complete edition in this project.

See [test report](integration-report-20261017.html),
[source manifest](integration-source-manifest.json) and
[proposal draft](upstream-feature-request-draft.txt).
