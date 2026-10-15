# NPC overlap resolution must not cross a wall

The older failed ARM Hunt left a living maze werewolf at
(-1153.088, 1192.929, -263.960), inside the end of a narrow wall. Its authored
position was (664.608, -1011.349, -269.651). Cross sections of the real collision
mesh show a closed space around the saved position, so pathfinding cannot
provide a physical escape from that state.

An independent native probe starts at the authored placement and uses normal
`npcMoveTo` plus gravity, with no quest scripts or position repairs. Seed 53
and a series of authored path-point targets reproduce entry into the same
pocket. In target leg 14, frame 41, an 18.33-unit attempted movement resolves
from (-1145.171, 1300.686, -203.130) to
(-1169.135, 1272.077, -210.879). Its upper-body segment crosses a vertical
collision face. The endpoint sphere's sideways correction has pushed through
the wall. Four more ordinary frames carry the actor into the saved pocket.

Evidence remains under `build/outer-ring-{geometry,seed53-entry}-probe.*`,
`build/outer-ring-pathpoint-gravity-targets-probe.log`, and
`build/outer-ring-pocket-cross-sections.png`. These contain private converted
geometry or observations and are not included in source distribution.

## Correction and regression

Ground movement now checks the resolved upper-body segment against the loaded
collision meshes before committing it, as player movement already does. The
lower sample starts above the existing 80-unit NPC step allowance. A blocked
resolution leaves the original position intact and returns the normal blocked
movement result, allowing the existing path and obstacle logic to continue.
Flying/swimming movement, path-grid data, quest scripts and monitor limits are
unchanged. An actor already saved inside a wall is not teleported out.

`tools/test/test-npc-wall-crossing.ps1 -Data <converted GOTY data>` builds and
links the real engine. It first verifies that the required wall exists, then
replays the isolated physical step. Baseline: the actor crosses triangle 3625
and the test fails. Corrected: movement is refused and no crossing occurs.
Hand-authored geometry also checks that 50- and 80-unit stairs remain walkable
and a 120-unit wall blocks the movement. No game geometry is embedded in the
test source. Results: `build/npc-wall-crossing-{before,after}.log`.

## Verification scope

- Corrected native main quest: all 193 expectations pass strictly.
- Corrected native human Hunt: all 35 expectations pass strictly, from the
  accepted actual ARM Karstaag checkpoint.
- Corrected native Tribunal: 226 expectations pass before the authored random
  matchmaking failure (global 8 instead of the case's required success 7).
  The full attempt fails and is preserved, including downstream failures.
  This is not accepted as a complete Tribunal result.
- A separate regression continuation from the prior program's accepted
  successful-date checkpoint passes all 138 remaining expectations strictly.
  It records flight charge before continuing. This does not replace a full
  current-program storyline verification.
- Corrected ARM human Hunt: all 35 expectations pass strictly from the same
  accepted actual ARM Karstaag checkpoint. Evidence:
  `build/npc-wall-hunt35-cia{,-game,-engine}.log`, ending save in
  `build/npc-wall-hunt35-cia-saves-20261015/`.
- Corrected ARM full Tribunal attempt reaches the same authored failed date
  after 226 passing expectations. It was deliberately stopped after the
  downstream failures: 269 passed, 21 failed, five driver failures, no monitor,
  load or save errors, and no complete ending. Its logged checkpoints are
  archived for diagnosis, not accepted storyline evidence. Receipt:
  `build/npc-wall-tribunal369-cia-result.json`.
- This program's full ARM main-quest replay passes all 194 expectations
  strictly, with no driver failures, monitor warnings, load/save errors or
  emulator faults. Its 41 logged checkpoints are archived under
  `build/npc-wall-main194-cia-saves-20261015/`; receipt:
  `build/npc-wall-main194-cia-result.json`. The preceding owner-save gate
  passes all 18 checks. Inherited test-character boosts remain.
- Physical testing, complete current-program Tribunal and broader
  navigation/mod certification remain open. The later NPC-wander candidate's
  full Tribunal result is recorded in `npc-wander-animation.md`.

Native evidence: `build/npc-wall-{main193,hunt35,tribunal369,tribunal-tail}-native`
with game logs. Two setup mistakes (missing Tribunal fixture and missing charge
snapshot in its first tail probe) are archived separately as invalid tests.

Frozen candidate CXI SHA256:
`501704cc466280144501aedfc016bbcca7efeefe8fe89d14a7fbf48b88922123`.
This frozen candidate was superseded by the NPC-wander candidate, which also
contains this wall-crossing fix. See `npc-wander-animation.md` for its current
SD deployment and verification scope.
