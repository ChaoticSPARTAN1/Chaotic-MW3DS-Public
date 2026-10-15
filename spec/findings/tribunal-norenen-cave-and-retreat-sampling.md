# Norenen cave approach and bounded retreat planning

Current result: the revised continuous Tribunal case passes **369/369 strictly
in native and actual CIA**, including the retained monitor checks, on the
latest underwater/audio candidate. See `tribunal-walked-continuous.md` and
`build/tribunal-current-full-southwest-first-result.json`. This supersedes the
open replay status below. It does not prove which change prevented the earlier
centurion warning; the focused probes did not reproduce that warning.

The continuous Tribunal route's first trip from the Norenen Dur entry cave to the Teeth door cut across a wall between disconnected path-grid groups. Replaying the actual failed CIA entry checkpoint reproduced the same stuck position (2218, -2050, -252) in native. Four ordinary walking points through the cave corridor fix that approach, without flight, a position injection, or collision changes.

The corrected approach passes 3 checks in native and ARM CXI/Azahar. The connected Tar return now passes 37 checks in both, ending at Almalexia with lit Trueflame and unchanged flight-item charge (997121). Logs: `build/tribunal-norenen-cave-approach-*` and `build/tribunal-tar-cave-corrected-*`. Actual CIA checkpoints are archived separately under their corresponding `*-cia-saves-20261015` folders. The full case now contains 369 expectations and retains its single original charge snapshot.

Combat retreat searches now run when the existing one-second movement sample changes the evidence of a failed chase. Previously the identical expensive searches could repeat every frame. The added scheduling assertion fails against the prior combat code; all 10 focused checks pass after the change, including physical retreat following the next sample. Existing hidden/visible-distance, flyer and swimmer cases pass 23 checks. The native main route passes 193/193, without driver failures, monitor warnings, or load/save errors (`build/retreat-sampling-main-native.log`).

This does not establish that the centurion warning in the earlier continuous CIA run is fixed. Ordinary checkpoint and placed-actor probes did not reproduce that warning. Actor step/drop limits and monitor rules are unchanged. The new full native Tribunal attempt stopped at 226 passes on the authored matchmaking outcome 8 rather than the case's required 7, without movement or monitor failures (`build/retreat-sampling-tribunal-full-native.log`). A strict continuous Tribunal completion remains open.
