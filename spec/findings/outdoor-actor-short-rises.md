# Short outdoor rises without authored path points

The small-rock descent correction exposed its matching ascent constraint:
an actor could use an 80-unit supported rise only when its next authored path
point was higher. Wilderness has no such path points. A synthetic 52-unit
outdoor step with a real riser and landing therefore fails against the
preceding code, despite the reachable support just beyond it.

Outdoor stepping now uses the existing supported stair lift before resolving
side-face collision, even without path points. The evasion floor sampler uses
the same 80-unit bound. Indoor behavior, larger steps/drops and missing support
retain their prior refusals. This does not change player movement, creature
identities, save format or monitor thresholds.

`build/outdoor-step-up-before.log` fails the added physical ascent assertion.
`build/outdoor-step-up-after.log` passes **23 checks**, covering the original
retreat cases, scheduling, short descents, the short ascent and retained indoor,
200-unit and unsupported-ground refusals. The new native main and continuous
Tribunal routes pass **193/193 + 369/369 strictly** in
`build/outdoor-step-up-main193-native.log` and
`build/outdoor-step-up-tribunal369-native.log`.

The first Good Beast escort also needs a gentler initial route and a correction
for a waypoint under a large rock. Collision probes put that rock's top near
Z 1601 while the LAND-only waypoint requested Z 1176. The revised route goes
around it and defeats the hostile mounted Riekling through ordinary combat.
The focused escort passes **7/7 strictly** from the rejected attempt's healed
checkpoint (`build/bloodmoon-beast-escort-rock-around-native.log`); this is
investigative evidence, not acceptance of that earlier failed full attempt.
The entire revised Beasts case separately passes **19/19 strictly** from the
paid-healing-preparation ending (`build/bloodmoon-walked-beasts-gentle-native.log`).
The bear ends alive at health 900, `BM_Stones` reaches 80, and flight charge
remains 997115. The source is a native continuation of the actual CIA Trees
ending; subsequent ARM source/replay gates remain open.

The private ARM build is `build/outdoor-step-up-preview.cxi`, SHA256
`75B5BC17366827EF4D6F56954229CD017FB3802EBF3AC28C89CA7A868E966F52`.
Its matching focused escort replay is running. It has not replaced the verified
SD installer, which remains the earlier D42B outdoor-descent/UI/audio program.
