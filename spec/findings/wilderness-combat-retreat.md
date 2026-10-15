# Retreat when a wilderness chase has no usable path

The actual Ristaag return leaves a mounted riekling at (-157362, 201668, 1275)
trying to reach a player about 4800 units away and 737 units higher. It can see
the player, so the existing hidden-enemy disengagement condition does not apply.
Its cell, `ext_m20_24`, has no authored path grid. The existing unreachable-path
retreat only searched grid points and therefore found no escape destination.

The correction searches nearby ground after the grid search fails. Side rays
and sampled foot support enforce the existing body, rise and drop limits. Each
candidate is then tested through ordinary `npcStep` movement. Trial position,
pick box, moved marker and swimming marker are restored before simulation
continues. Flying and swimming-capable creatures are excluded from this ground
planner because their stepper can change modes and update external placement.

A selected direct ground route is followed with bounded normal movement steps.
It is not replaced with a distant town's path grid. Interior routing, combat
distances, crime rules and monitor thresholds are unchanged.

This completes a missing case of the existing unreachable-path action.
[OpenMW's combat implementation](https://gitlab.com/OpenMW/openmw/-/blob/master/apps/openmw/mwmechanics/aicombat.cpp)
also selects a flee action when it cannot construct an attack path; its retreat
can wait once the enemy is beyond `fFleeDistance` and out of sight. This port
continues to use its existing retreat timer and disengagement rules.

## Physical movement evidence

Quest assertions alone are insufficient. A full native replay with an extra
ordinary 30-second wait at the return ridge passes all 29 checks and records
real coordinate progress. One retreat advances 115.4 units toward its goal;
another advances 233.0 units before leaving combat at the existing 5000-unit
distance. The creature's later saved position can be near its home again, so
that ending position alone is not evidence that the retreat failed.

`tools/test/verify_ground_retreat.py` validates coordinate progress toward the
planned goal. It rejects the earlier log containing destination announcements
without movement samples. It accepts both native movement episodes and the
ARM Ristaag episode, which advances 115.3 units toward its goal. No teleports,
new items, extra kills or monitor waivers are used.

## Verification scope

- Final ground-only program: native main 193, Tribunal 369 and the extended
  continuous Ristaag route 29 all pass strictly.
- ARM program `76958a01`: focused bear looting 8 and full actual-lineage
  Ristaag 29 pass strictly. Karstaag from that accepted ending also passes all
  33 ARM checks strictly.
- Final ARM program `41b6d6b2` adds the stricter flying/swimming exclusion for
  trials. Its full main replay is running separately; the riekling is a ground
  creature under both guards. The final human Hunt from the actual new ARM
  Karstaag ending passes all 35 checks strictly in both native and ARM.
- Full GOTY, final Hunt navigation, physical verification and broader mod
  certification remain open. The later cross-border floor candidate was deployed
  for device testing; see [actor-cross-border-floor.md](actor-cross-border-floor.md).

Evidence uses `build/ground-retreat-land-{main193,tribunal369,ristaag-observe29}-native`,
`build/ground-retreat-motion-observe-native`, and
`build/bloodmoon-walked-ristaag-ground-retreat-cia` prefixes with game logs.
Final ARM CXI: `build/ground-retreat-land-preview.cxi`, SHA256
`41b6d6b25a54b6e4327333c38e55163e43b8461a5e3ec0ddd1e383689a20f84c`.

The verified PC-only package is
`build/ground-retreat-land-next-package-20261015/MW3DS-Next-SD-Update.zip`,
SHA256 `92e09f24ada89ef0c77d29fac998bec88e3934e58a8ed9b98fb15beeae89c5af`.
The 217 entries pass CRC and byte comparisons against the frozen installer and
214 data assets. Current-program ARM owner-save checks 18, casting controls 19,
four fresh-process setting checks and charged-swing cancellation 13 also pass.
All 25 stat fields, 28 complete inventory rows and journals match the original
owner save. Title ID/version and embedded HOME audio are verified. No owner
save or settings are included. Receipt: `build/ground-retreat-land-result.json`.
