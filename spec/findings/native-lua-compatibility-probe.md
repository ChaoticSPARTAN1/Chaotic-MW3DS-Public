# Native execution of the experimental Lua host

## Verification gap

The default native engine substitutes Lua entry points with stubs. Its story
checks therefore provide no evidence that selected OpenMW Lua scripts execute.
An optional native mode now compiles the actual `lua_scripts.cpp` and
`lua_runtime.cpp`, linked with a separate Windows LuaJIT interpreter library.

`tools/test/native/build-lua.ps1` builds that library from the existing LuaJIT
source cache in an ignored folder. The ARM source/build remains separate. JIT
and FFI are disabled. `MW3DS_NATIVE_LUA_DIR` selects the native headers/library;
without it the default stub build is retained. The native frontend mirrors the
Lua start, update, stop and reload calls in the device frontend.

The existing console cases pass on the real host: **16** mode checks, **6**
selected-object checks and **5** async/timer checks. A new save/reload case
passes **3** checks: a console variable is set, the session reloads, its old
unsavable state is gone, and a fresh Lua expression executes. Evidence:

- `build/native-lua-build.log`
- `build/native-lua-goty-console-lua-modes.log`
- `build/native-lua-goty-console-lua-selected.log`
- `build/native-lua-goty-console-lua-async.log`
- `build/native-lua-reload-control.log`

The same reload case passes **3/3** in Azahar using the actual current CIA
program, with no warnings/errors and zero emulator faults:
`build/lua-reload-azahar.log`, `build/lua-reload-game.log` and
`build/lua-reload-engine.log`.

## Selected-profile result

`tools/test/test-lua-profile.ps1 -Data build/modular-goty-world` copies the Lua
folder to a new private run and arms only that copy. Other converted assets are
referenced read-only; the pack used by the active emulator replays is unchanged.
The probe requires a real VM, considers every descriptor entry, checks required
global/player startup entries, rejects unsupported scopes and checks for runtime
errors. It records the source load-order hash and raw diagnostics.

The selected profile is **incomplete**: all **58** entries are considered, but
only **2** load initially. They are Perfectionist's skills provider and
Completionist's quest provider; both subsequently fail in `onUpdate` because
`self:sendEvent` is unavailable. **35 global/player scripts fail startup**, and
**21 scopes are rejected**. The first missing package errors name
`openmw.ambient`, `openmw.input`, `openmw.interfaces`, `openmw.storage`,
`openmw.types`, `openmw.util` and `openmw.world`. This is a lower bound on missing
API coverage: subsequent imports and handlers have not run yet.

Evidence: `build/native-lua-selected-profile-result.json`,
`build/native-lua-selected-profile-probe/3ds/mw3ds/log.txt` and
`build/native-lua-selected-profile-gate.log`. The probe's failing result is
expected until these capabilities are implemented. It must not be reported as
a successful compatibility test because the process itself exits normally.

The `startup` fixture supplies global and player programs whose `onInit` and
`onUpdate` handlers print diagnostic messages. The probe passes both; normal
prints are not treated as errors. The `update-error` fixture loads successfully,
then deliberately fails in `onUpdate`; the probe correctly fails on its runtime
error. Evidence: `build/native-lua-startup-control.log` and
`build/native-lua-runtime-error-control.log`.

## Remaining scope

This harness enables direct engine/API work without substituting a stub or
enabling experimental scripts in the live data pack. It does not establish
complete Lua mod behavior, persistent Lua state, custom-object/menu lifecycle,
ARM memory limits, physical controls or rendering. Those remain required gates.
The native feature equivalents in `spec/native-mod-parity.md` are distinct from
executing the source descriptors. The current CIA memory replays use unchanged
device program images; this change does not replace their pending results.
