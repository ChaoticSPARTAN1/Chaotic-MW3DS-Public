# Modular-world allocation pressure

## Reference parsing and transfer

The full modular GOTY pack exhausted the fragmented regular heap at the initial
Seyda Neen exterior load. GDB stopped in `std::vector<Ref>` growth from 128 to 256
entries in `parseRefs`. Each Ref occupies 1100 bytes on this target. Aggregate
free bytes did not imply a sufficiently large contiguous block.

Parsed references now use segmented storage, matching `World::refs`. Transfer
releases each parsed block before allocating its replacement in the world. Merely
changing the temporary container still failed when both complete sets coexisted.
Reference order, slot assignment and generated contents are preserved.

Evidence: `build/floor-contact-modular-gdb.txt` and
`build/parsed-ref-deque-oom-gdb.txt`.

## New 3DS memory grant

CIA packaging requests the 178 MB application mode. The startup heap override
queries the actual remaining process grant, bounds the regular heap to libctru's
96 MiB virtual range, and assigns the remainder to linear memory. Smaller grants
retain libctru's normal split. The private CIA boots in Azahar with 98304 KB
regular and 80836 KB linear memory. The separate 3DSX fallback check passes all
six assertions with its smaller grant (91320 KB regular, 32768 KB linear).

The platform definitions and default split are documented in devkitPro's
[os.h](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/os.h)
and [allocateHeaps.c](https://github.com/devkitPro/libctru/blob/master/libctru/source/system/allocateHeaps.c).
The larger grant alone does not fix fragmentation.

## Collision decoding scratch

With the larger grant, a later GDB replay stopped in a temporary 84911-element
u16 index buffer (169822 bytes), despite roughly 9.9 MB aggregate regular heap
space and more than 43 MB free linear memory.

The collision reader now reconstructs planar index and packed vertex data
directly into their final arrays using fixed 256-record chunks. It also widens
raw u16 indices in chunks. Wrapping sums, signed vertex values, file positions,
padding and supported v5/v6/v7 layouts are preserved. Other large plane
transpositions can use temporary linear storage when the extended pool has room,
leaving an eight MiB margin. That scratch is released immediately.

`tools/test/test_collision_stream.cpp` contains 54 synthetic complete fixtures
covering both index widths, empty arrays, chunk boundaries, wrapping values and
an 84911-index grid list, plus truncated-input rejection. Both the archived
decoder and the new decoder reproduce the same expected arrays exactly.
Evidence: `build/new3ds-extended-memory-oom-gdb.txt`,
`build/collision-stream-unit.log`, and `build/collision-stream-before-unit.log`.

The synthetic check can be rebuilt and run from the repository root:

```powershell
python -m ziglang c++ tools/test/test_collision_stream.cpp source/collision.cpp -std=c++17 -O1 -ffp-contract=off -Itools/test/native/stub -Iinclude -o build/collision-stream-unit.exe
& build/collision-stream-unit.exe
```

## Collision array storage

A debugger replay of the chunked decoder catches the first remaining failure
inside the final collision triangle vector, with 47268352 bytes free in linear
memory and one decoded stream open. A direct 256032-byte regular allocation at
that point returns null; the same allocation in linear memory succeeds and can
be freed. The mesh has 21336 triangles and needs 64008 u32 triangle indices.
Evidence: `build/collision-stream-first-oom-gdb.txt` and
`build/collision-stream-first-oom-game.log`.

The 3DS collision arrays now use an allocator that first tries regular memory,
then available extended linear memory while retaining eight MiB for other
work. Admission and allocation share the existing linear lock. Each vector
releases memory to its originating pool; these CPU-only buffers need no GPU
retirement. The native vectors and global new/delete behavior are unchanged.
Allocation fallback events are logged without holding the linear lock.

## Shared CPU arrays and working space

The actor-weight failure uses the same allocator through `CpuArray`. Actor source
positions, palettes, influence data, morph data and pose arrays share this storage
with collision arrays. The next intermediate run passes the assassin spawn and
reaches step 928 with 81 assertions and no load/driver/save errors, then fails on
a 38334-byte temporary distant-static buffer. GDB records that failure with
51060992 bytes free in linear memory:
`build/actor-cpu-fallback-auto-oom-gdb.txt`.

Distant-static input, small planar scratch, first-person influence input and movie
frame input now also use `CpuArray`. The allocator prefers available extended
linear space for arrays of at least 64 KiB when regular usage reaches the heap
limit minus 16 MiB. This leaves regular working space for reference parsing,
scripts and smaller containers. Either pool can still be tried if the preferred
one cannot fit the request; eight MiB of linear space remains protected. CPU
buffers release to their originating pool immediately. Native `CpuArray` is an
alias of the standard vector.

## Retained resources in the memory monitor

Five comparable Caius-house entries show that free linear memory plus recorded
resident resources remains within seven KiB, while UI textures grow from 1684 to
3374 KiB. The former sound-only allowance treated this legitimate owned texture
growth as lost memory. Exterior entry diagnostics also show different resident
cell counts and in-progress decoded files, so those samples require their workload
context.

The monitor now includes actual retained UI texture, distant-land and first-person
buffer bytes alongside its existing decoded-sound allowance. It still requires
at least eight visits and four successive decreases of more than 64 KiB. It does
not add the global CPU or decoded-stream counters to the allowance: those could
include an abandoned load.

`tools/test/test-memory-monitor.ps1 -Data build/modular-goty-world` exercises the
real native engine with ten round trips between two interiors. Constant 5120 KiB
held outside the tracked resources yields 20/20 cell checks and zero warnings.
Increasing that unaccounted hold by 512 KiB each round yields 20/20 checks and
exactly the two expected memory warnings, one for each interior, with no other
errors. Both controls pass. Evidence:
`build/balanced-cpu-memory-public-controls.log` and
`build/memory-monitor-controls/20261015-035509-91b85f/result.json`.

## Verification and remaining failures

The final native program passes the connected prison-ship Morrowind route:
193/193 assertions, zero driver failures, monitor warnings, load errors or save
errors. Ten related native navigation/AI/floor regressions also pass with strict
navigation. Evidence: `build/collision-stream-full-main-native.log` and
`build/collision-stream-regressions.log`.

The actual new CIA's extracted program still fails the full modular Azahar run.
Before collision-array fallback, it passes startup and reaches step 729, but background allocation failures begin
earlier at `ext_m12_11`; subsequent retries fail and the main thread eventually
exhausts memory loading Caldera. The run meets 65 assertions before stopping,
with one memory monitor warning and 19 load errors. Its retained logs are
`build/collision-stream-modular-full-main-azahar.log`,
`build/collision-stream-modular-stall-game.log`, and
`build/collision-stream-modular-stall-crash.log`.

With collision-array fallback, the actual private CIA's extracted program reaches
step 909 and passes 79 assertions, including the Corprus cure. There are zero
load errors, zero driver failures and zero save failures; two repeat-visit memory
warnings remain. The main thread then exhausts regular memory while loading the
Dark Brotherhood assassin after rest. Its retained logs are
`build/collision-fallback-full-main-azahar.log`,
`build/collision-fallback-stall-game.log`, and
`build/collision-fallback-stall-crash.log`. The corresponding native run is still
193/193 and strictly clean: `build/collision-fallback-full-main-native.log`.

Entry diagnostics now report resident geometry, actor buffers, world textures,
distant land, first-person and UI textures, collision linear buffers, open decoded
buffers, deferred GPU frees, sound cache and streaming state. They do not change
the warning thresholds. Recorded exterior entries already show two versus five
resident cells and sometimes a 1712 KB decoded buffer in progress, so entry samples
must be interpreted alongside their workload. The instrumented native
Balmora/Caldera round trip passes five checks; the latest instrumented CIA builds.
Evidence: `build/memory-entry-ui-native.log`,
`build/memory-entry-ui-cia-build.log`, and
`build/collision-memory-diagnostic-full-main-game.log`.

A subsequent automatic debugger replay identifies another allocation limit in
`readMesh`: the skinned actor's per-vertex float influence weights. The first
failure in that replay occurs while attaching a spawned creature at Urshilaku,
with 48974080 bytes of linear memory free. It stops earlier than the assassin
case because the exact streaming/attachment workload varies. Evidence:
`build/collision-memory-batch-oom-gdb.txt` and
`build/collision-memory-batch-stop-game.log`.

The balanced shared-allocator candidate builds as a CIA and passes the connected
native main route **193/193**, with no warnings or driver/load/save errors:
`build/balanced-cpu-memory-full-main-native.log`. Its codec check passes all 54
fixtures and truncated-input rejection:
`build/balanced-cpu-memory-codec-unit.log`. Its full modular Azahar replay later
stopped at step 748 with unmapped reference accesses. The ensuing lifetime and
startup-font corrections are recorded in
`reference-sound-lifetime-and-startup-font.md`; they reach 106 passing assertions
before the next regular-memory limit. No complete 3DS main-route pass is claimed.

## Skeleton cache and inflater scratch

Both later full emulator replays stop at exterior step 1462 near Ahemmusa. The
reference/font run has two `Z_MEM_ERROR` inflater failures for slaughterfish;
both runs report a failed slaughterfish texture and then a main-thread allocation
stop, despite roughly 49 MiB of linear memory remaining. There are zero emulator
unmapped/unreachable faults and zero repeat-visit monitor warnings. Evidence:
`build/ref-sound-font-stalled-game.log`,
`build/ref-sound-font-full-main-azahar.log`,
`build/atlas-final-full-main-stalled-game.log` and
`build/atlas-final-full-main-azahar.log`. The runner now counts cell texture
failures as load errors; its older zero-load count excluded that message.

Zlib's internal allocator previously used ordinary memory even when the decoded
output had moved to linear memory. The reader now supplies matched allocation
callbacks for inflater scratch. Each allocation remembers its heap; allocation
failure remains a normal error return. The public free-owned output contract
of `zreadAll` is preserved. Cached skeleton keys and associated CPU arrays now
use the shared allocator. The pressure preference includes arrays of at least
4 KiB, keeping medium animation buffers from consuming the regular working space.
Native arrays retain their ordinary vector representation.

`tools/test/test-zfile-scratch.ps1` builds a fixture without game data. It disables
both reader and default-zlib ordinary allocations. All **20 checks pass**,
covering exact output, ownership, failed scratch allocation cleanup, empty data,
checksum corruption, truncation and mismatched sizes. The archived old reader
fails the output check with those allocation failures. Evidence:
`build/zfile-scratch-public-runner.log` and `build/zfile-scratch-before.log`.

An actual CIA replay from `test_uber-main-quest-b1.sav` holds an extra 8 MiB on
the regular heap, follows the authored flight through Kogoruhn to Ahemmusa, and
finishes with a successful save and final frame. The preceding CIA reaches the
destination but exhausts ordinary memory preparing its final save, as captured
in `build/ahemmusa-heap-probe-gdb.txt`. The updated replay passes with zero
driver, monitor, load, save or emulator faults:
`build/skeleton-scratch-pressure-azahar.log`. Its final profile reports 84574 KiB
of regular heap used versus 90295 KiB before the earlier save failure. These are
matched checkpoint/pressure runs; they do not establish a complete main route.

The updated native main route passes **193/193**, with system fonts disabled,
and zero warnings or driver/load/save errors:
`build/skeleton-scratch-full-main-native.log`. The exact updated CIA's full
modular emulator replay later passes Ahemmusa and reaches 132 passing assertions.
It is stopped after the Hlaalu bridge fall prevents three quest/item checks;
there are 12 driver failures, three monitors, zero load/save errors and zero
emulator faults. The monitors are two repeat-visit memory warnings and the
player's Hlaalu fall. The fall is addressed separately in
`player-neighbor-floor-support.md`; no complete main-route pass is claimed.

### Direct skeleton-cache ownership

The shared skeleton cache now reports only its own live linear allocations,
walking the cache under its existing load lock. It is separate from the global
CPU allocation counter. For example, a later Balmora guild visit reports 3656 KiB
of CPU arrays, of which 3489 KiB belong to the shared skeleton cache; an early
visit reports 124 KiB, all owned by that cache. These owned bytes are included
in the retained-resource sample. Global CPU and decoded-buffer totals remain
excluded, so the accounting does not automatically absorb abandoned loads.

The same native steady/loss controls still pass 20 checks each, with zero warnings
for steady memory and exactly two expected warnings for deliberate loss:
`build/skeleton-cache-accounting-memory-controls.log`. The actual CIA replay
still records memory warnings for exterior Balmora and its guild despite this
correction. Its exterior entries include an active stream, variable decoded
buffers and different actor workloads. The guild's world texture bytes also
grow across visits. These remaining changes require further ownership and
sampling analysis; they have not been suppressed. That replay was stopped after
the Hlaalu fall invalidated the route: 128 passed expectations, three failed
expectations, 12 driver failures, three monitors and zero load/save errors.
Evidence: `build/skeleton-cache-accounting-full-main-azahar.log`. The subsequent
first-person ownership correction is recorded in
`first-person-retained-memory.md`; exterior workload warnings remain open.

These changes address measured allocation peaks; they do not establish a full
3DS main quest pass or resolve all allocation pressure. Investigation of further
regular allocations and the repeat-visit warnings continues. The SD card remains
on the prior preview. Full emulator, full GOTY, general Lua/mod and physical-device
gates remain open.
