# Grounded ramp ascent during horizontal substeps

## Reproduction and change

The rejected continuous Tribunal CIA attempt fell beneath a flat floor while
approaching the top of the Passage of the Walker ramp. A separate probe using
that cell's decoded collision reproduces three under-floor cases among 1,576
sampled traversals at 30 Hz and 100 ms frame times. The failing cases use 100 ms
frames. This probe establishes a physics defect; it does not establish that
frame timing caused the original CIA failure, whose scripted steps use 30 Hz.

A synthetic 42-degree ramp joining two flat floors reproduces the defect
without private assets. A long frame crosses several horizontal substeps, but
previously checked the ascending floor only after all of them. Near the crest,
the body push could move the feet beyond the 34-unit upward floor query and
under the upper floor.

`playerUpdate` now follows a rising walkable floor during each horizontal
substep when the player was grounded, has headroom, and is neither jumping,
levitating nor swimming. Each rise still uses the existing step and slope
limits and checks body clearance. Gravity, jump integration, collision meshes
and monitor thresholds remain unchanged.

## Verification

- `test-player-ramps.ps1`: **16 checks**, including grounded ascent and descent
  at 30 Hz and 100 ms, walking off a real edge, a normal jump and a low ceiling.
  The preceding implementation fails the ramp-support assertion.
- The same actual Walker collision probe reports zero sampled under-floor
  cases with the correction, compared with three before it.
- Existing streamed-support fixture: **8 checks**. Airtime fixture: **9 checks**,
  preserving both genuine continuous-fall and missing-floor warnings.
- Main-story native replay: **193/193 strictly**, with the accepted prison-ship
  arrival save and development Clockwork pack.
- Continuous Clockwork route on the exact existing-profile SD candidate:
  **56/56 strictly in native and actual CIA**, with completed CIA final frame
  and save, stage 110 and unchanged flight-item charge 997115.

The new full Tribunal native attempt reaches 226 expectations without warnings
but fails the authored matchmaking success assertion (outcome 8). The new
continuous CIA attempt passes the former Walker player-floor problem and the
matchmaking success branch, but reports a stuck projectile centurion in
Hearthfire Hall and later fails the Norenen-dur doorway approach. It was
stopped after 281 met expectations, eight failed expectations, 42 driver
failures and 26 monitor warnings, including downstream cascades. It does not
finish and is not a strict complete Tribunal pass.

## Local evidence and deployment state

Evidence is in `build/player-ramps-before.log`, `-after.log`, `-support.log`,
`-airtime.log`, `build/player-ramps-main-full-correct-data-native.log` and its
game log; `build/player-ramps-clockwork-full-native.log`, `-native-game.log`,
`-azahar.log`, `-game.log`, `-engine.log`, `-final.bmp`, `-final-save.json` and
`build/player-ramps-clockwork-full-cia-saves-20261015/`.
`build/player-ramps-tribunal-full-native.log`, `-native-game.log`, `-azahar.log`,
`-game.log`, `-engine.log` and
`build/player-ramps-tribunal-full-cia-failed-20261015/` preserve rejected full
attempts. Failed main replay setup probes with a missing save or wrong data
directory are not runtime regression evidence.

The private candidate is `build/player-ramps-preview.cia`, SHA-256
`dedd4b37d01645ea6a977d2306820195325bd3515f4ec6e1c61b217594cec169`;
its extracted program is `build/player-ramps-preview.cxi`, SHA-256
`8c26b5628ee6ef9f6480411f466285300d8a9718f3ee6e088b40233da03a27ec`.
It retains HOME title ID `000400000F3D5000` and the private artwork/music.
The canonical deployed-preview installer and verification marker remain the
previous verified version. The SD card is absent, so no SD files or owner
saves changed. Physical validation and the remaining full-goal gates are open.
