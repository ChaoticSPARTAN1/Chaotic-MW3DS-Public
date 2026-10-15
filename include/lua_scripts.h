#pragma once

#include <string>
#include <vector>

struct Session;

// Experimental Lua host: opt-in per data pack until OpenMW API coverage is complete.
int luaScriptsStart(const char* dataDir, Session* session); // loaded count, -1 disabled, -2 invalid pack
void luaScriptsUpdate(float dt);
void luaScriptsStop();

// Evaluate one typed command in a persistent, bounded Lua console state.
// mode: 1 player, 2 global, 3 selected object, 4 menu.
std::vector<std::string> luaConsoleRun(const char* dataDir, Session* session, int mode,
                                      int selectedRef, const std::string& input);
