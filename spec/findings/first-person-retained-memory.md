# First-person cache ownership in repeat-visit memory samples

## Missing owners

The repeat-visit monitor previously counted first-person vertex and index
buffers alone. Cached equipment pieces also retain textures in the world's
texture cache. Their CPU arrays, the assembled view model's separate CPU arrays
and its private skeleton arrays can use linear memory under pressure.

`ViewModel::linearBytes()` now measures those owners. Each texture pointer is
counted once even when several pieces or meshes reference it. Rendered mesh GPU
buffers alias cached piece buffers, so those GPU allocations are counted only
through the piece. CPU arrays use the allocator's actual linear allocation size;
ordinary heap allocations contribute zero. Shared world skeleton ownership is
still measured separately.

The entry diagnostic reports both total `first person` ownership and the old
`FP geometry` subtotal. A warmed Balmora visit in the actual CIA replay reports
240 KB total versus 98 KB geometry. This establishes missing ownership; it does
not establish that every remaining visit decline is explained.

## Verification

`tools/test/test-viewmodel-retention.ps1` builds and runs six checks without game
data. They cover texture size, duplicate references within and between pieces,
an unrelated 64 KiB allocation, and removal of all pieces. Native CPU arrays use
ordinary memory, so these checks do not simulate the 3DS CPU allocator.

The existing monitor controls pass 20 steady-memory expectations with no warning
and 20 deliberate-loss expectations with both expected warnings. Monitor visit
counts and decline thresholds are unchanged. Global CPU and decode counters are
not added to the retained-resource allowance.

Evidence: `build/first-person-retention-public-runner.log`,
`build/first-person-retained-entry-snapshot.log`,
`build/first-person-accounting-memory-controls.log`,
`build/first-person-accounting-native-build.log` and
`build/first-person-accounting-cia-build.log`.

The exact CIA's full modular main-route replay finishes **193/193** with zero
driver/load/save errors or emulator faults and two Balmora memory monitors.
Evidence: `build/first-person-accounting-full-main-azahar.log` and its archived
`-game.log` / `-engine.log` files. Its immutable
program is `build/first-person-accounting-preview.cxi`, SHA-256
`56ad940a103709111806336642dbf848ca40902d61fb2b9603ad406a9885cf9a`.
The previous player-support replay finishes all 193 expectations but fails
strictly on an Ilunibi descent warning and three exterior memory reports. It has
zero driver/load/save errors and zero emulator faults. A focused Ilunibi checkpoint case passes one cell
expectation in native and Azahar without warnings; the new full replay also
passes that descent without a warning. Subsequent resident-owner and continuous
airtime corrections are described in `resident-resource-memory-sampling.md` and
`player-continuous-airtime.md`. The preceding cache-accounting replay was stopped after the Hlaalu
fall invalidated its route: 128 passed expectations, three failed expectations,
12 driver failures and three monitor warnings, with no load/save errors.

Full emulator completion, full GOTY, general Lua/mod compatibility and physical
New 3DS gates remain open. The SD preview has not been updated.
