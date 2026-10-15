# Running script contexts and reference-cache pressure

A long-play Bloodmoon save repeatedly parsed distant cells every frame under
ARM heap pressure. The repeated cells were Caius's house, Carius's chambers,
Craftsmen's Hall and `ext_m22_21`. Their geometry was not needed nearby.

Running global scripts retained object contexts in those cells. Eviction freed
their references and converted each context to a cell/index pair; `scriptsRun`
then reloaded the whole object file to restore the context on its next frame.
The age guard only protected freshly loaded cells. Successful named-reference
lookups also failed to refresh that age.

`World::evictCells` now retains cells containing placed-reference contexts of
running scripts. Stopped scripts permit eviction again. `findRefAnywhere`
refreshes the owning cell's cache age on a successful lookup, preserving its
existing visible/disabled target selection. Cold cells remain reclaimable;
streaming admission and memory reserves are unchanged.

## Evidence

The same actual ARM cure save, immutable data, seed, emulator settings and
15-second idle input were compared before and after the change. These are
emulator measurements of this save, not physical New 3DS benchmarks.

| Measurement | Border program before | Cache program after |
|---|---:|---:|
| Median frame update | 177.67 ms | 14.32 ms |
| Median script time | 153.29 ms | 0.82 ms |
| Median reported FPS | 5.0 | 26.2 |
| Repeated reads of the four distant cells | 473 | 0 |
| Reference pressure evictions during idle | 453 | 0 |
| Strict ARM checks | 3 | 3 |

Refreshing only named lookups left the problem unchanged (473 distant reads,
152.92 ms median script time). Retaining running contexts resolves this case.
The after screenshot still shows Korst and the surrounding Skaal Village.

Regression coverage:

- `python tools/test/test_script_ref_cache.py`: forced eviction preserves named
  visible/disabled targets and a running context, refreshes a reused target,
  and reclaims stopped/unused targets.
- `goty-main-bloodmoon-script-cache-idle`: the actual ARM cure save and idle
  comparison, three strict checks.
- Native main quest 193, Tribunal 369, revised Totem 12 and Ristaag from the
  historical native Totem ending 29 all pass strictly.
- Revised Totem passes all 12 checks strictly on ARM from the actual ARM cure
  ending, including normal chest retrieval and the walking return.

Receipt: `build/script-ref-context-cache-result.json`; timing comparison:
`build/script-ref-context-cache-performance-result.json`. Logs, exact inputs,
program hashes, source/ending save hashes and screenshot are retained alongside
those receipts. Private ARM CXI SHA256:
`924ced007084b56053d1f263c0e685e2dce9613edad1b3ea31387268c79f516b`.

The private program is not on SD. The full Ristaag case also passes **29 strict ARM checks** from the actual
ARM Totem ending. The full ARM main-quest replay, physical heap/performance
checks and broader mod certification remain open.
Ristaag from the new ARM Totem ending has a separate mounted-riekling movement
warning in native replay; all 29 quest checks alone do not establish a strict
pass. Dynamically spawned object contexts are not covered by this fixture.

## Completed ARM main replay on the cache-only program

The previously running `924ced00` ARM replay has now finished all 193 quest
expectations, with no failed expectations, driver failures, or load/save errors.
It is a strict failure because two monitors fired: residual linear memory fell
on successive Ald-ruhn visits (76262, 74700, 74534, 74400 KiB), and a
`db_assassin3` ran in place at (-26967, 149152, 711). Both remain open evidence;
the final save is not an accepted strict storyline checkpoint. Logs are
`build/script-ref-context-cache-main193-cia{,-game,-engine}.log`.

The separate casting-reload `90a2bc6c` main replay remains in progress with an
additional explicit Quick casting On expectation. Neither run certifies the
newer `9c1b1cd7` streaming-reference program.

## Casting-On ARM main replay result

The separate `90a2bc6c` run has now finished. It passes the explicit Quick casting
On assertion and 192 of the 193 story expectations, but fails the required
`B8_MeetVivec` stage 5 check. Danso Indules is below the Temple plaza: the driver
stands at z1054 while Danso is at z-95. Activation fails, followed by the journal
wait timeout. There are no monitor, load or save warnings. The result is a
strict failure: 193 passing expectations, one failed expectation and two driver
failures. Its final ending is not accepted.

The log records Danso falling from z1054 to a floor at z-95 earlier in the run.
The pre-B8 `test_uber-main-quest-b3.sav` already contains that bad position, at
x32757.84, just across the exterior boundary from its owning cell `ext_4_m13`.
`actorFloorMaybeUnloaded` checks eight neighbours around the feet but not the
cell directly under them. A cross-border actor can therefore have a missing
under-foot cell even while its owning cell is live. This is a concrete code
gap and a hypothesis for this failure; the actor's exact coordinates and loaded
support at the moment of the fall still need verification.

Evidence: `build/quick-casting-reload-main194-cia{,-game,-engine}.log` and its
retained pre-B8 checkpoint. The newer `41b6d6b2` main replay is running; no
current-program ARM main pass is claimed.
