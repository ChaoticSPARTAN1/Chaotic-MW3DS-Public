#pragma once

#include <cstddef>

// Manual reports are private files on the SD card. A configured LAN receiver is
// contacted only when the player presses Bug It; a failed transfer never loses
// the on-card copy. Crash handlers use the fixed-size snapshot without allocating.
void bugItSnapshot(const char* cell, float x, float y, float z,
	float health, float magicka, float fatigue, int loadedCells);
bool bugItReport(const char* details, char* outPath, size_t outPathSize, bool* sent);
void bugItCapturePending(); // main loop: after C3D_FrameBegin, when the last frame is ready
void bugItCrashAppend(const char* reason);
bool bugItCaptureLogs(char* outPath, size_t capacity); // existing runtime/crash/watchdog tails only
