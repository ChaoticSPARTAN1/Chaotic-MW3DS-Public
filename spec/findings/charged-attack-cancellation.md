# Canceling a charged melee attack

An explicit sheath now cancels the pending melee charge before releasing Use
can produce a hit. Holding Use on that same frame cannot start another charge.
The existing unequip animation still runs. A normal release still attacks.

The KILL driver uses the ordinary sheath control if its target dies while the
player has a blow raised. Previously a Skaal guard killed the aimed-at werewolf,
the driver released Use, and the pending blow hit that guard for 9.3 damage.
The assault bounty of 40 was correct; no crime rule has been changed.

## Evidence

- `player-cancel-charged-attack` uses real controller inputs with an Iron
  Sparksword. Before the fix it fails three of thirteen checks: both views
  release unwanted strikes and the final swing count is wrong. After the fix,
  all thirteen pass strictly in native and ARM runs, including normal release.
- Native full Skaal attack continuation from the actual ARM Strength ending
  passes all eleven checks, with flight charge 997115 and bounty zero.
- The independent native civilian crime case passes all eight checks, retaining
  assault 40 and murder 1000 for a total bounty of 1040.
- The ARM full attack continuation passes ten checks, including bounty zero,
  but fails to activate Korst after returning from the Greathall. His
  destination's reference data is evicted while its geometry is streaming;
  the first completed load is discarded. The driver times out before the retry
  finishes. This is a strict failure and its ending is not an accepted story
  checkpoint. It requires a separate streaming fix and replay.

Logs use `build/charged-attack-cancel-{before-native,after-native,cia}`,
`build/charged-attack-cancel-crime8-native`, and
`build/bloodmoon-walked-attack-cancel-fixed-{native,cia}` prefixes, with
matching game logs. The ARM CXI is frozen as
`build/charged-attack-cancel-preview.cxi`, SHA256
`686554ebbd96b14a28f212df8fb8dcb6c868de2179938caced321ffaeac4401e`.

The program remains on the PC. This work does not change the SD installer or
establish full GOTY or mod compatibility.

After retaining the streaming job's references, the actual ARM battle replay
passes all eleven checks strictly on CXI
`9c1b1cd7970ab75274a3e7fa8332767388667df3e6f02eb514722f6806a05ea9`.
See [streaming-reference-retention.md](streaming-reference-retention.md).
