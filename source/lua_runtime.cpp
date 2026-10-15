#include "lua_runtime.h"
#include "log.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

bool luaRuntimeSelfTest()
{
    lua_State* state = luaL_newstate();
    if (!state)
    {
        logf("Lua VM: allocation failed");
        return false;
    }
    const int status = luaL_loadstring(state, "return 6 * 7") || lua_pcall(state, 0, 1, 0);
    const bool pass = status == 0 && lua_isnumber(state, -1) && lua_tointeger(state, -1) == 42;
    logf("Lua VM: %s%s%s", pass ? "ready" : "FAILED",
         status ? ": " : "", status ? lua_tostring(state, -1) : "");
    lua_close(state);
    return pass;
}
