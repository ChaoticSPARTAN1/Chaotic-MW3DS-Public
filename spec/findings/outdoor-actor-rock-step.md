# Actors descending small outdoor rock edges

The walked Wind Stone route reproducibly reports a mounted Riekling chasing in
place in native. At (-173632, 205334, 166), the supporting footprint reaches a
rock lip while the terrain under the center is about Z 114. Nearby terrain
probes show a roughly 52-unit step off that support. This wilderness cell has
no authored path grid. The actor's ordinary 48-unit drop refusal leaves it
unable to step down; the sustained failed chase is a real movement warning.

Ordinary outdoor actors now accept supported descents up to 80 units, matching
the existing upper allowance for short rising steps. Both actual stepping and
the evasion clearance sampler use that bound. Indoor descents retain 48 units;
followers using the player's recorded outdoor trail retain their existing
250-unit allowance. Unsupported ground and larger drops are still refused.
No monitor thresholds, combat targets or actor identities change.

## Evidence

- The extended synthetic fixture fails its new 52-unit outdoor descent check
  against the previous code (`build/outdoor-rock-step-before.log`). The fixed
  fixture passes **17 checks**, including physical retreat, scheduling, the
  reproduced descent, indoor refusal, a 200-unit ledge and missing support
  (`build/outdoor-rock-step-after.log`).
- Before the fix, the complete walked Wind route meets all 12 expectations but
  has one Riekling movement warning (`build/bloodmoon-walked-wind-route3-native.log`).
  With the fix it passes **12/12 strictly**, preserving flight charge 997115,
  bounty zero and the living Riekling at full health. The actor moves rather
  than being disabled or removed (`build/bloodmoon-walked-wind-rock-step-native.log`).
- The fixed native main route passes **193/193 strictly** and continuous
  Tribunal passes **369/369 strictly** on the current compatible audio data:
  `build/outdoor-rock-step-main193-native.log` and
  `build/outdoor-rock-step-tribunal369-native.log`.

The preceding ARM program passes the Wind route's 12 checks without reproducing
the native movement warning (`build/bloodmoon-walked-wind-route3-cia.log`). This
does not invalidate the deterministic native reproduction or establish a
physical-device reproduction. The new ARM program's matching Wind replay also
passes **12/12 strictly**, with completed final frame/save, unchanged flight
charge 997115 and zero warnings/errors. Its inputs match the public case. The
saved Riekling remains alive at health 400. Evidence:
`build/bloodmoon-walked-wind-rock-step-cia.log`, game/engine logs, final frame/save
and the hashed `-result.json` receipt. CIA checkpoints are preserved in
`build/bloodmoon-walked-wind-rock-step-cia-saves-20261015/`. Private CXI SHA256:
`D42B898616FF1C7F4F83374911257EA084D458416BFCE5F8308FE95AB4DD7D64`.
The matching CIA contains that exact tested CXI and retains the original HOME
icon/banner and title ID. The current owner's copied save passes **18/18** ARM
load/save checks. All 25 stats fields, 28 inventory identities/counts/equipped
states and the journal compare equal. Its source gold is 9,999,978; the old
private fixture's 10,000,000 assumption is stale. The exact source-derived
fixture and full comparison establish preservation, rather than changing the
character to satisfy the old fixture. The physical source hash is unchanged.

The new CIA is now `J:/cias/MW3DS-Latest.cia`, read back with SHA256
`5870D5D701476F1D8C853A8F63FE64897F04E4ACDB926C31E5B8D93149CB8655`.
All 175 installed data-overlay files still match the tested candidate. Existing
SD save, metadata, settings and runtime-file hashes are unchanged. The previous
installer and local ZIP are backed up on PC under
`build/outdoor-rock-step-sd-deploy-20261015/`; the verified cleanup leaves one
MW3DS installer. The refreshed update ZIP passes CRC and every asset/CIA hash.
It retains all earlier HUD, inventory touch, underwater/audio and default-crawl
changes. Installation and physical play remain pending.

The newly discovered missing-case harness failure is also corrected:
`run-test.ps1` now stops at its input read when a case is absent, before opening
an emulator. The earlier empty run is rejected and does not count as a test.
