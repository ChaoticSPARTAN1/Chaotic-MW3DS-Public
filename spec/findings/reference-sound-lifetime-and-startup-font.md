# Reference sound ownership and startup font checks

## Reference slots and transient sound owners

The balanced-memory emulator replay reached 66 story checks without allocation
errors or monitor warnings, then produced unmapped reads in
`Session::updateLoopSounds`, at `World::active` and loop-vector erasure. The
debugger's signal frame was less useful than the emulator's recorded fault PCs.
Evidence: `build/balanced-cpu-memory-fault-azahar.log` and
`build/balanced-cpu-memory-auto-oom-gdb.txt`.

A synthetic native fixture independently reproduces a lifetime error: evicting a
cell releases its Ref slots but leaves looping and script-sound entries holding
their numeric IDs. Those entries can outlive the deque's tail or attach to a new
object reusing the slot. `World::active` also lacked an upper reference bound and
a resolved-cell bound.

The central slot-release function now notifies the session before reuse. The
session stops and removes loops in the range and removes the old script-sound
metadata. Other owners remain intact. Active-reference queries validate both
indices. World callbacks are rebound when startup replaces a failed saved world.

Run `tools/test/test-ref-sound-lifetime.ps1` to build the synthetic fixture. It
passes 15 checks covering eviction, retained owners, reused slots, invalid
references and invalid cells. The archived pre-fix executable fails its first
sound-cleanup assertion. Evidence: `build/ref-sound-lifetime-before.log` and
`build/ref-sound-lifetime-unit.log`.

## Emulator fault detection

The old test matcher recognized `UnmappedRead32` but missed Azahar's current
`unmapped Read32` format. The runner now accepts both. Checks against legacy,
current and unreachable-code examples recognize all three and exclude an ordinary
FPS line. The corrected matcher finds 73948 fault lines in the earlier balanced
replay, mostly repeated startup-font reads. Earlier emulator verdicts using the
old matcher do not establish a fault-free boot.

## Startup without a shared system font

This emulator configuration has no mapped shared font. The old UI still queried
its metrics and parsed text. Guarding metric access alone left two invalid reads:
creating a Citro2D text buffer also initializes shared-font sheets, as shown in
[Citro2D's text implementation](https://github.com/devkitPro/citro2d/blob/master/source/text.c).

Startup now checks font availability before metrics or text-buffer creation. A
small original bitmap font is rendered through a 32 KiB texture atlas for startup
and error text when system text is unavailable. The selected game theme supplies
its full font after loading. The atlas is accounted for as an owned UI resource
and freed at UI shutdown. Native tests can force the missing-font path with
`NATIVE_NO_SYSTEM_FONT=1`.

The actual CIA's program renders a readable missing-data message and records zero
unmapped/unreachable faults. Its image was visually inspected:
`build/loading-font-atlas.png`; engine log:
`build/loading-font-atlas-engine.log`. An intermediate pixel-rectangle fallback
had an unreliable blank capture and was replaced before this check passed.

## Current verification scope

The native main route passes **193/193**, with zero warnings or driver/load/save
errors, with system-font availability disabled:
`build/atlas-final-full-main-native.log`. The preceding reference/font build also
passes 193/193 in native. Both full modular emulator replays reach 106 passing
assertions and then exhaust regular memory at exterior step 1462. Both record
zero unmapped/unreachable faults and zero monitor warnings. The reference/font
run records two inflate failures; the exact atlas run reaches the same allocation
stop without those failures. Both report a failed slaughterfish texture. These
are incomplete routes, not 3DS main-quest passes. The later allocation work is
recorded in `modular-world-allocation-pressure.md`. Full GOTY, general Lua/mod and
physical-device gates remain open; no new preview has been copied to the SD card.
