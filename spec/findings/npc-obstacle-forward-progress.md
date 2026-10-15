# NPC obstacle progress and detour floors

## Causes and correction

The connected Falura Llervu escort repeatedly stopped near `(123677, 42946, 128)` in Tel Aruhn. The body oscillated against collision while its next grid point remained `(123838, 42908, 201)`. Individual sideways/backward nudges occasionally exceeded one quarter of an intended step and reset the obstacle timer despite negligible net travel.

An initial correction counted forward displacement. It cleared that original dock stall, but two later reproducible failures remained: forward/backward collision jitter near `(124630, 42216, -52)` still reset the timer, and evasion near `(124323, 42364, 90)` chose directions with clear body rays but a floor the normal stepper rejected. Tracing the latter showed the next floor at approximately -26 while the player trail remained around 67; the existing ledge guard correctly refused that step.

The final `npcMoveTo` correction measures net travel over a half-second window. It reuses the existing, previously unused `lastPos` scratch field; no per-reference memory or save fields are added. Before choosing a detour, grounded actors sample the floor footprint along it and apply the stepper's existing water, drop and player-trail limits. Flying and swimming creatures retain their free-movement rules. Collision and floor resolution, actor speeds, quest actions and the stuck monitor remain in use. Temporary diagnostic traces were removed.

## Evidence

- Original baseline: `build/falura-step-trace.log` and `build/native-falura-step-trace/3ds/mw3ds/log.txt` reproduce the first dock stall on the previous program with temporary logging. Five quest checks pass, but the actual stuck monitor fails the route.
- Intermediate negative controls: `goty-falura-dock-jitter` (seed 8) and `goty-falura-dock-floor` (seed 16) each emit a stuck warning on `build/falura-forward-progress-before-water.exe`. All five assertions still pass, demonstrating why the monitor is a required gate. Logs: `build/falura-jitter-baseline.log` and `build/falura-floor-baseline.log`.
- Final native: both seeded cases pass five expectations with zero driver failures, monitors, load errors or save errors (`build/falura-net-jitter-native.log`, `build/falura-net-floor-native.log`). Twenty timing seeds pass all five checks without warnings; the intermediate executable failed seeds 8, 16 and 19. Probe summaries: `build/falura-net-floor-seed-probes.log` and `build/falura-dock-seed-probes.log`.
- The unchanged full escort reproduction passes bride stages 45, 47, 50, 55 and 60 without warnings: `build/falura-net-full-escort-native.log`. It uses the authored dialogue and the original walking route; no NPC placement or rescue is added.
- Eight related cases pass with strict navigation: escort, script AI, wander, upstairs, levitating stairs, both flee-distance cases and the actual Arkngthand descent. Results: `build/native-results/20261015-003506`.
- The 3DS program and private code-only HOME CIA build succeed. The program tested in the final Azahar checks is the NCCH extracted directly from that CIA, using the same game.json hash as the compatible SD data. Both floor-detour and jitter cases pass five checks each without warnings in Azahar. Logs: `build/falura-net-goty-falura-dock-floor-azahar.log` and `build/falura-net-goty-falura-dock-jitter-azahar.log`.

## Full-route and emulator limits

The final connected prison-ship native main route meets **193/193** story/item checks with zero driver, load or save failures. No Falura or Grazelands rat monitor occurs. It still fails strictly on four reports: Danso Indules 1886 units above the floor at `(32780, -99484, 1054)`, a player fall near `(-16629, 54764, 2590)` in Ald'ruhn, and the same Vivec ordinator 33 units below the floor twice near `(35178, -90483, -95)`. Earlier intermittent warnings remain open. See `build/falura-net-floor-full-main.log` and its runtime SD log.

The earlier forward-only full run met 193 checks but retained one water-side Falura warning (`build/falura-progress-full-main-valid.log`). Its first attempted run omitted the required prison-ship arrival checkpoint and was stopped; `build/falura-progress-full-main-missing-fixture.log` is an invalid fixture, not evidence about the code. Subsequent full runs copied the arrival save before starting.

Modular Azahar replays of the intermediate program failed while streaming: the full escort had 77 load errors and stalled after the original dock, and a separate dock replay stalled while attaching a cell. A direct CIA launch also failed to start because the emulator expects a runnable content image; final checks use the verified extracted NCCH. The intermediate compatible NCCH replay met five checks but reported the same second floor-detour stall. These failed runs are preserved rather than counted as passes.

Physical New 3DS validation, a completed strict full-route emulator run, and the broader Lua/mod compatibility and release gates remain open.
