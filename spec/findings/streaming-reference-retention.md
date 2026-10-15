# Retain references during exterior streaming

The actual ARM Strength-to-Skaal-attack continuation exposed a second failure
after the charged-swing correction. Korst was correctly relocated to
`ext_m20_25`, immediately south of the player returning from the Greathall.
While that cell's geometry loaded in the background, ordinary reference-cache
cleanup evicted its references. `finishStreamJob` correctly rejected geometry
whose references were no longer resident. Loading began again, but the test
driver's search expired before the second load was integrated.

The rejected replay passes ten expectations, including zero bounty, but fails
Korst activation and the final journal stage. Its saved ending is failure
evidence only. The exact sequence is retained in
`build/bloodmoon-walked-attack-cancel-fixed-cia-game.log`:

- 70408860: destination references read during Korst's relocation.
- 70418878: destination references evicted during the active background load.
- 70427017: first geometry read finishes; it cannot be integrated.
- 70429663: destination references read again.
- 70437873: driver search times out.
- 70441009: second background load finally integrates.

## Correction and scope

`World::evictCells` excludes the one cell owned by `streamJob`. The pin remains
after the worker finishes, until integration or cancellation releases the job.
Other unused cells remain eligible for normal cleanup. This preserves both
the reference slots and the path points that integration needs. It changes no
memory thresholds, search timeouts, quest rules, or monitor conditions.

`test_stream_ref_retention.py` exercises the real cache eviction against a
synthetic stream job. The uncorrected code fails with exit 2 after freeing the
job's cell. The corrected code retains its reference identity and path points
while running and after worker completion, reclaims the other five cells, and
releases the final cell once the job is canceled. The script-context cache
regression also passes.

The ARM candidate is frozen as `build/stream-ref-retention-preview.cxi`, SHA256
`9c1b1cd7970ab75274a3e7fa8332767388667df3e6f02eb514722f6806a05ea9`.
Its full actual-lineage battle replay now passes all eleven ARM checks strictly,
including Korst's return conversation, final journal 50 and bounty zero. The
carried-potion cure from that actual ARM ending passes eight strict checks in
both native and ARM. The subsequent Totem quest passes twelve strict ARM checks
from the actual ARM cure ending. The next Ristaag continuation is rejected:
all quest stages complete, but flight charge falls by one during bear looting
and a mounted riekling emits a movement warning. Karstaag was not started from
that failed ending.

The identical candidate also passes native main 193 and Tribunal 369, ARM
casting controls 19, fresh-process Off/On restarts 4, charged cancellation 13,
and owner-save roundtrip 18. The roundtrip retains all 25 stat fields, all 28
complete inventory rows and the journals. This candidate has not been copied
to SD. Full current-program ARM GOTY and physical verification remain open.

Evidence: `build/stream-ref-retention-{before,after}-native.log`,
`build/stream-ref-retention-arm-build.log`, and
`build/bloodmoon-walked-attack-stream-retained-cia*`.

The PC-only update package is
`build/stream-ref-retention-next-package-20261015/MW3DS-Next-SD-Update.zip`,
SHA256 `ddf441c794880f5a5b872ca050cecd82a087c42c7af5cf77e4d8f85125a2b371`.
All 217 entries pass CRC checks; the installer and all 214 data files match
their frozen sources. Its CIA SHA256 is
`ca489bb03704a06271df8c8da9e2d30a444a79fee1044a85eeef9ab503d00435`.
The title ID/version and embedded non-silent HOME clip are verified directly.
No owner save or settings are included. `build/stream-ref-retention-result.json`
records the exact scope and outstanding failures. The deployed Latest hash
remains `7fd59194c00eae0d2aaf7f359a8807fdbe5244a74a8d983c72f3fbf69eb472a7`.
