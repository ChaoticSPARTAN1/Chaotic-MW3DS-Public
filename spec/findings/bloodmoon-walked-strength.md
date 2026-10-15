# Walked Test of Strength

`goty-main-bloodmoon-walked-strength` passes **31 strict native checks** from the
accepted native Wisdom trial ending. It learns Heart-Fang's next assignment,
walks to the relocated Korst, dives through Lake Fjalding's real opening and
enters both cave doors. Aesliip's full story unlocks the alliance choice. The
player waits for him, keeps him nearby for the cavern door, defeats the ten
Frost Daedra with carried weapons, receives the ring, returns through the
doors, swims beneath the ice to shore and reports to Korst at `BM_Draugr` 100.
There is one starting LOAD and seed, with no intermediate loads or seeds,
position changes, granted gear/spells, topic injection or magicka refill.
Inherited test boosts and GOD:2 remain; this is not a physical unassisted run.

The ending retains flight charge 997115 and bounty zero. There are no failed
expectations, driver errors, monitor warnings, load/save errors, navigation
warps or crosshair fallbacks. Receipt:
`build/bloodmoon-walked-strength-native-result.json`; exact inputs/logs use
the `build/bloodmoon-walked-strength-ally-wait` prefix.

## Submerged route fidelity

The explicit `WALKTO:@x,y,z:dive` driver mode previously selected exterior
path-grid points on top of the ice. It also replanned onto that surface route
after the ordinary swimming search. An otherwise valid entry wandered away,
reloaded cells rapidly and failed the strict monitor gate. The dive flag now
keeps those authored underwater waypoints on the swimming input path; collision
and activation checks, trial strokes and failure limits remain in force.

`goty-main-bloodmoon-walked-strength-entry` contains the same four-check inputs
as the focused scratch run. The before program reaches the cave but emits a
cell reload warning; the corrected program passes strictly in native and ARM.
The final ARM cave frame was inspected. Evidence uses the
`build/bloodmoon-strength-open-mouth-before`,
`build/bloodmoon-strength-open-mouth` and
`build/bloodmoon-strength-dive-grid-cia` prefixes.

The collision sections identify the cave mouth beneath the western ice arch.
Approaching its north side permits normal crosshair activation. Returning to
a nearby flat ice edge triggered the driver's carried levitation fallback and
spent 16 charges; that attempt is rejected. Swimming under the ice to Korst's
shore passes with no flight. Attempting to sprint ahead of Aesliip also left
him behind; waiting and keeping escort distance fixes that route.

The full ARM Strength replay subsequently passes all **31 checks strictly** on
the private dive-grid program, from the same native Trial ending. Its ending
save and final frame complete, and the final Korst frame was inspected. This
does not establish an uninterrupted ARM lineage from the pending Good Beast
and Wisdom trial continuations. The current-program Good Beast replay is still
running. The later attack's initial failed checkpoints remain rejected; its
new native correction and pending ARM replay are described in
`scripted-combat-crime-and-relocation.md`.

The SD remains on the separately verified quick-casting installer. This
follow-up changes explicit test navigation and does not require an SD update.
