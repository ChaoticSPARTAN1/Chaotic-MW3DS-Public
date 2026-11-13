#pragma once

#include <3ds.h>
#include <string>
#include <vector>

#include "ui.h"

// Save files on the SD card and saves shipped with the game data.
//   sdmc:/3ds/chaotic-mw3ds-integration/save.json         default-pack autosave
//   sdmc:/3ds/chaotic-mw3ds-integration/saves/save_N.json default-pack manual saves
//   sdmc:/3ds/chaotic-mw3ds-integration/pack-save/<pack>/save.json and saves/ for selected packs
//   <dataDir>/saves/*.json            bundled starting points (e.g. Balmora), read-only
// Each save has a one-line "<file>.meta" beside it: name \t place \t level \t time (ms since 1900),
// so the list doesn't have to parse whole saves.

// Call once after the selected data pack is known, before listing/loading saves.
void savesSetPack(const std::string& pack);
const char* autosavePath();

struct SaveInfo
{
	std::string path;
	std::string title;       // "Tester - Balmora"
	std::string detail;      // "Level 3, 24 Sep 2026 14:02" / "Autosave" / "Starting point"
	u64 time = 0;
	u64 order = 0;          // Monotonic metadata sequence, independent of the console clock.
	bool autosave = false, bundled = false;
};

void writeSaveMeta(const char* savePath, const std::string& name, const std::string& place, int level, u64 timeMs);
// Autosave and the player's saves together, newest first, then bundled starting points.
std::vector<SaveInfo> savesList(const char* dataDir);
// Refresh on menu entry so externally copied saves are visible. Writes update
// the warm list without rereading all metadata after the SD write.
void forgetSavesList();
void forgetSave(const std::string& path);
extern int g_saveListReads, g_saveMetaReads;
// A new, unused path in kSaveDir
std::string saveNewPath();

// The list as UI rows; returns the row activated this frame (tap or A) or -1
int uiSaveList(UiList& list, const std::vector<SaveInfo>& saves, float x, float y, float w, float h, bool keys = true);
