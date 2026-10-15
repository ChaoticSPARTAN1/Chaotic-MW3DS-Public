#include "lua_scripts.h"
#include "cJSON.h"
#include "log.h"
#include "session.h"

#include <3ds.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace {
constexpr size_t MAX_SOURCE = 1024 * 1024;
constexpr size_t MAX_SCRIPT_MEMORY = 8 * 1024 * 1024;
constexpr size_t MAX_TOTAL_MEMORY = 32 * 1024 * 1024;
constexpr int MAX_INSTRUCTIONS = 5000000;
constexpr size_t MAX_TIMERS = 128;
char programKey, modulesKey;
size_t totalLuaMemory = 0;

struct Program {
    struct Timer { double due; int callback; bool gameTime; };
    lua_State* state = nullptr;
    Session* session = nullptr;
    std::string root, name;
    size_t memory = 0;
    int instructions = 0;
    int onUpdate = LUA_NOREF;
    int contextMode = 0;
    int selectedRef = -1;
    u32 selectedHash = 0;
    int selectedCell = -1;
    std::string selectedId;
    std::vector<std::string>* consoleOutput = nullptr;
    std::vector<Timer> timers;
    bool failed = false;
    ~Program() { if (state) lua_close(state); }
};
std::vector<std::unique_ptr<Program>> programs;
std::unique_ptr<Program> consolePrograms[4];

void* limitedAlloc(void* context, void* ptr, size_t oldSize, size_t newSize)
{
    Program* program = static_cast<Program*>(context);
    if (!ptr) oldSize = 0;
    if (!newSize) {
        free(ptr);
        if (ptr) {
            program->memory -= std::min(oldSize, program->memory);
            totalLuaMemory -= std::min(oldSize, totalLuaMemory);
        }
        return nullptr;
    }
    if (newSize > oldSize &&
        (newSize - oldSize > MAX_SCRIPT_MEMORY - program->memory ||
         newSize - oldSize > MAX_TOTAL_MEMORY - totalLuaMemory)) return nullptr;
    void* next = realloc(ptr, newSize);
    if (next) {
        program->memory = program->memory - std::min(oldSize, program->memory) + newSize;
        totalLuaMemory = totalLuaMemory - std::min(oldSize, totalLuaMemory) + newSize;
    }
    return next;
}

std::string readSmall(const std::string& path)
{
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return {};
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return {}; }
    long length = ftell(file);
    if (length < 1 || (size_t)length > MAX_SOURCE || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return {};
    }
    std::string text((size_t)length, '\0');
    bool ok = fread(&text[0], 1, text.size(), file) == text.size();
    fclose(file);
    return ok ? text : std::string();
}

bool safePath(const std::string& path)
{
    if (path.size() < 5 || path.size() > 200 || path[0] == '/' || path.find("..") != std::string::npos ||
        path.find(':') != std::string::npos || path.find('\\') != std::string::npos ||
        path.substr(path.size() - 4) != ".lua") return false;
    for (unsigned char ch : path)
        if (!isalnum(ch) && ch != '_' && ch != '-' && ch != '.' && ch != '/') return false;
    return true;
}

void countInstructions(lua_State* state, lua_Debug*)
{
    lua_pushlightuserdata(state, &programKey);
    lua_rawget(state, LUA_REGISTRYINDEX);
    Program* program = static_cast<Program*>(lua_touserdata(state, -1));
    lua_pop(state, 1);
    if (program && (program->instructions += 1000) > MAX_INSTRUCTIONS)
        luaL_error(state, "MW3DS Lua instruction limit exceeded");
}

std::string luaValueString(lua_State* state, int index)
{
    int type = lua_type(state, index);
    if (type == LUA_TBOOLEAN) return lua_toboolean(state, index) ? "true" : "false";
    if (type == LUA_TNIL) return "nil";
    const char* value = lua_tostring(state, index);
    return value ? value : lua_typename(state, type);
}

int logPrint(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    std::string line;
    for (int i = 1; i <= lua_gettop(state); ++i) {
        if (i > 1) line += '\t';
        line += luaValueString(state, i);
    }
    logf("Lua %s: %s", program->name.c_str(), line.c_str());
    if (program->consoleOutput && program->consoleOutput->size() < 12)
        program->consoleOutput->push_back(line.substr(0, 180));
    return 0;
}

int realTime(lua_State* state)
{
    lua_pushnumber(state, (double)osGetTime() / 1000.0);
    return 1;
}

int gameTime(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    lua_pushnumber(state, program->session->w.gameHour * 3600.0);
    return 1;
}

int simulationTime(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    lua_pushnumber(state, program->session->w.time);
    return 1;
}

int simulationTimeScale(lua_State* state)
{
    // MW3DS advances simulation once per real-time update while the world runs.
    lua_pushnumber(state, 1.0);
    return 1;
}

int gameTimeScale(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    lua_pushnumber(state, program->session->w.timescale());
    return 1;
}

int worldPaused(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    lua_pushboolean(state, program->session->worldPaused());
    return 1;
}

int getGMST(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    std::string id = lower(luaL_checkstring(state, 1));
    const GameData& game = program->session->w.game;
    auto number = game.gmstNum.find(id);
    if (number != game.gmstNum.end()) { lua_pushnumber(state, number->second); return 1; }
    auto text = game.gmstText.find(id);
    if (text != game.gmstText.end()) { lua_pushstring(state, text->second.c_str()); return 1; }
    lua_pushnil(state);
    return 1;
}

int showMessage(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    program->session->notify(luaL_checkstring(state, 1));
    return 0;
}

int menuState(lua_State* state)
{
    // A menu Lua console is available only after a game Session has started.
    lua_pushinteger(state, 2);
    return 1;
}

int newUnsavableTimer(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    // OpenMW async methods use a colon call: package, delay, callback.
    luaL_checktype(state, 1, LUA_TTABLE);
    double delay = luaL_checknumber(state, 2);
    luaL_checktype(state, 3, LUA_TFUNCTION);
    if (!std::isfinite(delay) || delay < 0.0 || delay > 86400.0 * 365.0)
        return luaL_error(state, "timer delay must be finite and within 0..31536000 seconds");
    if (program->timers.size() >= MAX_TIMERS)
        return luaL_error(state, "MW3DS Lua timer limit exceeded");
    bool game = lua_toboolean(state, lua_upvalueindex(2));
    double now = game ? program->session->w.gameHour * 3600.0 : program->session->w.time;
    lua_pushvalue(state, 3);
    int callback = luaL_ref(state, LUA_REGISTRYINDEX);
    program->timers.push_back({ now + delay, callback, game });
    return 0;
}

void runTimers(Program* program)
{
    if (!program || program->failed || program->timers.empty()) return;
    const double simulation = program->session->w.time;
    const double game = program->session->w.gameHour * 3600.0;
    std::vector<Program::Timer> due;
    for (size_t i = 0; i < program->timers.size();)
    {
        const Program::Timer& timer = program->timers[i];
        if ((timer.gameTime ? game : simulation) < timer.due) { ++i; continue; }
        due.push_back(timer);
        program->timers.erase(program->timers.begin() + i);
    }
    lua_State* state = program->state;
    for (const Program::Timer& timer : due)
    {
        if (!program->failed)
        {
            lua_rawgeti(state, LUA_REGISTRYINDEX, timer.callback);
            program->instructions = 0;
            if (lua_pcall(state, 0, 0, 0) != 0)
            {
                logf("Lua %s timer: %s", program->name.c_str(), lua_tostring(state, -1));
                lua_pop(state, 1);
                program->failed = true;
            }
        }
        luaL_unref(state, LUA_REGISTRYINDEX, timer.callback);
    }
}

const Ref* selfRef(const Program* program)
{
    if (program->contextMode != 3 || program->selectedRef < 0 ||
        program->selectedRef >= (int)program->session->w.refs.size()) return nullptr;
    const World& world = program->session->w;
    const Ref& ref = world.refs[program->selectedRef];
    if (!world.active(program->selectedRef) || ref.baseHash != program->selectedHash ||
        ref.cell != program->selectedCell || ref.idLower != program->selectedId) return nullptr;
    return &ref;
}

int selfIsValid(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    lua_pushboolean(state, program->contextMode == 1 || selfRef(program) != nullptr);
    return 1;
}

int selfIndex(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    const char* field = luaL_checkstring(state, 2);
    if (!strcmp(field, "object")) { lua_pushvalue(state, 1); return 1; }
    if (!strcmp(field, "isValid") || !strcmp(field, "isActive")) {
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, selfIsValid, 1);
        return 1;
    }
    const Ref* ref = selfRef(program);
    if (program->contextMode == 3 && !ref)
        return luaL_error(state, "selected object is no longer active");
    if (!strcmp(field, "recordId")) {
        lua_pushstring(state, ref ? ref->idLower.c_str() : "player");
        return 1;
    }
    if (!strcmp(field, "position")) {
        const float* pos = ref ? ref->pos : program->session->w.player.feet;
        lua_newtable(state);
        lua_pushnumber(state, pos[0]); lua_setfield(state, -2, "x");
        lua_pushnumber(state, pos[1]); lua_setfield(state, -2, "y");
        lua_pushnumber(state, pos[2]); lua_setfield(state, -2, "z");
        return 1;
    }
    if (!strcmp(field, "cell")) {
        const World& world = program->session->w;
        int cell = ref ? world.placeOf(program->selectedRef) : world.current;
        if (cell < 0 || cell >= (int)world.cells.size()) { lua_pushnil(state); return 1; }
        lua_newtable(state);
        lua_pushstring(state, world.cells[cell].name.c_str()); lua_setfield(state, -2, "name");
        lua_pushboolean(state, !world.cells[cell].interior); lua_setfield(state, -2, "isExterior");
        return 1;
    }
    if (!strcmp(field, "scale")) { lua_pushnumber(state, ref ? ref->scale : 1.0); return 1; }
    if (!strcmp(field, "count")) { lua_pushinteger(state, ref ? ref->count : 1); return 1; }
    if (!strcmp(field, "enabled")) { lua_pushboolean(state, !ref || ref->enabled); return 1; }
    return 0;
}

int selfReadOnly(lua_State* state)
{
    return luaL_error(state, "openmw.self is read-only in this Lua host");
}

void pushSelf(lua_State* state, Program* program)
{
    lua_newtable(state);
    lua_newtable(state);
    lua_pushlightuserdata(state, program);
    lua_pushcclosure(state, selfIndex, 1);
    lua_setfield(state, -2, "__index");
    lua_pushcfunction(state, selfReadOnly);
    lua_setfield(state, -2, "__newindex");
    lua_setmetatable(state, -2);
}

void builtin(lua_State* state, Program* program, const std::string& name)
{
    if (name == "openmw.self") { pushSelf(state, program); return; }
    lua_newtable(state);
    if (name == "openmw.core") {
        lua_pushcfunction(state, realTime);
        lua_setfield(state, -2, "getRealTime");
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, gameTime, 1);
        lua_setfield(state, -2, "getGameTime");
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, simulationTime, 1);
        lua_setfield(state, -2, "getSimulationTime");
        lua_pushcfunction(state, simulationTimeScale);
        lua_setfield(state, -2, "getSimulationTimeScale");
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, gameTimeScale, 1);
        lua_setfield(state, -2, "getGameTimeScale");
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, worldPaused, 1);
        lua_setfield(state, -2, "isWorldPaused");
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, getGMST, 1);
        lua_setfield(state, -2, "getGMST");
    } else if (name == "openmw.ui") {
        lua_pushlightuserdata(state, program);
        lua_pushcclosure(state, showMessage, 1);
        lua_setfield(state, -2, "showMessage");
    } else if (name == "openmw.menu") {
        lua_newtable(state);
        lua_pushinteger(state, 0); lua_setfield(state, -2, "NoGame");
        lua_pushinteger(state, 1); lua_setfield(state, -2, "Ended");
        lua_pushinteger(state, 2); lua_setfield(state, -2, "Running");
        lua_setfield(state, -2, "STATE");
        lua_pushcfunction(state, menuState);
        lua_setfield(state, -2, "getState");
    } else if (name == "openmw.async") {
        lua_pushlightuserdata(state, program);
        lua_pushboolean(state, 0);
        lua_pushcclosure(state, newUnsavableTimer, 2);
        lua_setfield(state, -2, "newUnsavableSimulationTimer");
        lua_pushlightuserdata(state, program);
        lua_pushboolean(state, 1);
        lua_pushcclosure(state, newUnsavableTimer, 2);
        lua_setfield(state, -2, "newUnsavableGameTimer");
    }
}

int requireModule(lua_State* state)
{
    Program* program = static_cast<Program*>(lua_touserdata(state, lua_upvalueindex(1)));
    std::string name(luaL_checkstring(state, 1));
    if (name.empty() || name.size() > 128) return luaL_error(state, "invalid Lua module name");
    if (name == "math" || name == "string" || name == "table" || name == "coroutine") {
        lua_getglobal(state, name.c_str());
        return 1;
    }
    lua_pushlightuserdata(state, &modulesKey);
    lua_rawget(state, LUA_REGISTRYINDEX);
    lua_getfield(state, -1, name.c_str());
    if (!lua_isnil(state, -1)) { lua_remove(state, -2); return 1; }
    lua_pop(state, 2);

    if (name == "openmw.self" && program->contextMode != 1 && program->contextMode != 3)
        return luaL_error(state, "openmw.self requires player or selected-object context");
    if (name == "openmw.menu" && program->contextMode != 4)
        return luaL_error(state, "openmw.menu requires menu context");
    if (name == "openmw.core" || name == "openmw.ui" || name == "openmw.self"
        || name == "openmw.menu" || name == "openmw.async")
        builtin(state, program, name);
    else if (name.rfind("openmw.", 0) == 0)
        return luaL_error(state, "OpenMW API package %s is not supported yet", name.c_str());
    else {
        std::string relative = name;
        std::replace(relative.begin(), relative.end(), '.', '/');
        relative += ".lua";
        if (!safePath(relative)) return luaL_error(state, "unsafe Lua module path");
        std::string path = program->root + "/" + relative;
        std::string text = readSmall(path);
        if (text.empty()) {
            relative = name + "/init.lua";
            if (!safePath(relative)) return luaL_error(state, "unsafe Lua module path");
            path = program->root + "/" + relative;
            text = readSmall(path);
        }
        if (text.empty()) return luaL_error(state, "Lua module not found: %s", path.c_str());
        if (luaL_loadbuffer(state, text.data(), text.size(), path.c_str()) != 0 ||
            lua_pcall(state, 0, 1, 0) != 0) return lua_error(state);
        if (lua_isnil(state, -1)) { lua_pop(state, 1); lua_pushboolean(state, 1); }
    }
    lua_pushlightuserdata(state, &modulesKey);
    lua_rawget(state, LUA_REGISTRYINDEX);
    lua_pushvalue(state, -2);
    lua_setfield(state, -2, luaL_checkstring(state, 1));
    lua_pop(state, 1);
    return 1;
}

void openSandbox(Program* program)
{
    lua_State* state = program->state;
    luaL_openlibs(state);
    for (const char* name : {"io", "os", "debug", "package", "jit", "ffi", "dofile", "loadfile",
                             "loadstring", "module", "newproxy", "collectgarbage"}) {
        lua_pushnil(state);
        lua_setglobal(state, name);
    }
    lua_pushlightuserdata(state, &programKey);
    lua_pushlightuserdata(state, program);
    lua_rawset(state, LUA_REGISTRYINDEX);
    lua_pushlightuserdata(state, &modulesKey);
    lua_newtable(state);
    lua_rawset(state, LUA_REGISTRYINDEX);
    lua_pushlightuserdata(state, program);
    lua_pushcclosure(state, logPrint, 1);
    lua_setglobal(state, "print");
    lua_pushlightuserdata(state, program);
    lua_pushcclosure(state, requireModule, 1);
    lua_setglobal(state, "require");
    lua_sethook(state, countInstructions, LUA_MASKCOUNT, 1000);
}

bool startProgram(const std::string& root, const std::string& relative, Session* session, int mode)
{
    if (!safePath(relative) || relative.rfind("scripts/", 0) != 0) {
        logf("Lua: unsafe script path %s", relative.c_str());
        return false;
    }
    std::string path = root + "/" + relative;
    std::string text = readSmall(path);
    if (text.empty()) { logf("Lua: missing script %s", path.c_str()); return false; }
    std::unique_ptr<Program> program(new Program());
    program->root = root;
    program->name = relative;
    program->session = session;
    program->contextMode = mode;
    program->state = lua_newstate(limitedAlloc, program.get());
    if (!program->state) { logf("Lua: out of memory for %s", relative.c_str()); return false; }
    openSandbox(program.get());
    lua_State* state = program->state;
    if (luaL_loadbuffer(state, text.data(), text.size(), path.c_str()) != 0 ||
        lua_pcall(state, 0, 1, 0) != 0) {
        logf("Lua %s: %s", relative.c_str(), lua_tostring(state, -1));
        return false;
    }
    if (lua_istable(state, -1)) {
        for (const char* field : {"eventHandlers", "interface", "onSave", "onLoad"}) {
            lua_getfield(state, -1, field);
            bool present = !lua_isnil(state, -1);
            lua_pop(state, 1);
            if (present) {
                logf("Lua %s: %s is not supported yet", relative.c_str(), field);
                return false;
            }
        }
        lua_getfield(state, -1, "engineHandlers");
        if (lua_istable(state, -1)) {
            lua_pushnil(state);
            while (lua_next(state, -2)) {
                const char* handler = lua_type(state, -2) == LUA_TSTRING ? lua_tostring(state, -2) : nullptr;
                bool supported = handler && (!strcmp(handler, "onInit") || !strcmp(handler, "onUpdate"));
                lua_pop(state, 1);
                if (!supported) {
                    logf("Lua %s: engine handler %s is not supported yet", relative.c_str(), handler ? handler : "?");
                    return false;
                }
            }
            lua_getfield(state, -1, "onInit");
            if (lua_isfunction(state, -1)) {
                program->instructions = 0;
                if (lua_pcall(state, 0, 0, 0) != 0) {
                    logf("Lua %s onInit: %s", relative.c_str(), lua_tostring(state, -1));
                    return false;
                }
            } else lua_pop(state, 1);
            lua_getfield(state, -1, "onUpdate");
            if (lua_isfunction(state, -1)) program->onUpdate = luaL_ref(state, LUA_REGISTRYINDEX);
            else lua_pop(state, 1);
        }
        lua_pop(state, 1);
    }
    lua_pop(state, 1);
    logf("Lua: loaded %s (%lu KB)", relative.c_str(), (unsigned long)(program->memory / 1024));
    programs.push_back(std::move(program));
    return true;
}
} // namespace

int luaScriptsStart(const char* dataDir, Session* session)
{
    luaScriptsStop();
    if (!dataDir || !session) return -2;
    std::string root = std::string(dataDir) + "/lua";
    struct stat st;
    if (stat((root + "/enabled.txt").c_str(), &st) != 0) return -1;
    std::string text = readSmall(root + "/load-order.json");
    if (text.empty()) { logf("Lua: enabled but load-order.json missing"); return -2; }
    cJSON* json = cJSON_Parse(text.c_str());
    if (!json) { logf("Lua: invalid load-order.json"); return -2; }
    const cJSON* order = cJSON_GetObjectItem(json, "lua_order");
    const cJSON* descriptor;
    int loaded = 0, attempted = 0;
    cJSON_ArrayForEach(descriptor, order) {
        const cJSON* scripts = cJSON_GetObjectItem(descriptor, "scripts");
        const cJSON* script;
        cJSON_ArrayForEach(script, scripts) {
            if (++attempted > 128) break;
            const cJSON* flags = cJSON_GetObjectItem(script, "flags");
            const cJSON* path = cJSON_GetObjectItem(script, "path");
            if (!cJSON_IsString(flags) || !cJSON_IsString(path)) continue;
            if (strcmp(flags->valuestring, "GLOBAL") != 0 && strcmp(flags->valuestring, "PLAYER") != 0) {
                logf("Lua: %s scope unsupported: %s", flags->valuestring, path->valuestring);
                continue;
            }
            if (startProgram(root, path->valuestring, session,
                             strcmp(flags->valuestring, "PLAYER") == 0 ? 1 : 2)) ++loaded;
        }
        if (attempted > 128) break;
    }
    cJSON_Delete(json);
    logf("Lua: %d/%d scripts loaded (experimental)", loaded, attempted);
    return loaded;
}

void luaScriptsUpdate(float dt)
{
    for (auto& program : programs) {
        if (dt > 0.0f) runTimers(program.get());
        if (program->failed || program->onUpdate == LUA_NOREF) continue;
        lua_State* state = program->state;
        lua_rawgeti(state, LUA_REGISTRYINDEX, program->onUpdate);
        lua_pushnumber(state, dt);
        program->instructions = 0;
        if (lua_pcall(state, 1, 0, 0) != 0) {
            logf("Lua %s onUpdate: %s", program->name.c_str(), lua_tostring(state, -1));
            lua_pop(state, 1);
            program->failed = true;
        }
    }
    if (dt > 0.0f)
        for (auto& program : consolePrograms) runTimers(program.get());
}

std::vector<std::string> luaConsoleRun(const char* dataDir, Session* session, int mode,
                                      int selectedRef, const std::string& input)
{
    std::vector<std::string> output;
    if (!dataDir || !session || mode < 1 || mode > 4 || input.empty() || input.size() > 512) {
        output.push_back("Lua input must be 1..512 characters.");
        return output;
    }
    if (mode == 3 && (selectedRef < 0 || selectedRef >= (int)session->w.refs.size())) {
        output.push_back("Select an object before using luas.");
        return output;
    }
    std::unique_ptr<Program>& slot = consolePrograms[mode - 1];
    if (slot && (slot->session != session || (mode == 3 && slot->selectedRef != selectedRef)))
        slot.reset();
    if (!slot) {
        std::unique_ptr<Program> program(new Program());
        program->root = std::string(dataDir) + "/lua";
        program->name = mode == 1 ? "console/player" : mode == 2 ? "console/global"
            : mode == 3 ? "console/selected" : "console/menu";
        program->session = session;
        program->contextMode = mode;
        program->selectedRef = selectedRef;
        if (mode == 3) {
            const Ref& ref = session->w.refs[selectedRef];
            program->selectedHash = ref.baseHash;
            program->selectedCell = ref.cell;
            program->selectedId = ref.idLower;
        }
        program->state = lua_newstate(limitedAlloc, program.get());
        if (!program->state) {
            output.push_back("Lua VM could not allocate memory.");
            return output;
        }
        openSandbox(program.get());
        slot = std::move(program);
    }
    Program* program = slot.get();
    lua_State* state = program->state;
    lua_settop(state, 0);
    std::string source = input[0] == '=' ? "return " + input.substr(1) : input;
    int status = luaL_loadbuffer(state, source.data(), source.size(), "=console");
    if (status != 0) {
        const char* error = lua_tostring(state, -1);
        output.push_back(std::string("Lua syntax: ") + (error ? std::string(error).substr(0, 180) : "unknown error"));
        lua_settop(state, 0);
        return output;
    }
    program->instructions = 0;
    program->consoleOutput = &output;
    status = lua_pcall(state, 0, LUA_MULTRET, 0);
    program->consoleOutput = nullptr;
    if (status != 0) {
        const char* error = lua_tostring(state, -1);
        output.push_back(std::string("Lua error: ") + (error ? std::string(error).substr(0, 180) : "unknown error"));
    } else {
        int count = lua_gettop(state);
        for (int i = 1; i <= count && i <= 8; ++i) {
            std::string line = luaValueString(state, i);
            output.push_back("= " + line.substr(0, 180));
        }
        if (output.empty()) output.push_back("Lua: OK");
    }
    lua_settop(state, 0);
    return output;
}

void luaScriptsStop()
{
    programs.clear();
    for (auto& program : consolePrograms) program.reset();
}
