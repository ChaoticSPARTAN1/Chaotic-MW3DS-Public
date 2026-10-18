#include "bugit.h"
#include "log.h"
#include "screenshot.h"
#include "remote_assist.h"

#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

static const char* kDir = "sdmc:/3ds/chaotic-mw3ds-integration/bug-it";
static char s_snapshot[512] = "Game state not captured yet.";
static char s_pendingShot[180] = {};

void bugItCapturePending()
{
	if (!s_pendingShot[0]) return;
	if (screenshotSave(s_pendingShot))
		remoteAssistUpload(s_pendingShot, "shot", 0);
	s_pendingShot[0] = 0;
}

void bugItSnapshot(const char* cell, float x, float y, float z,
	float health, float magicka, float fatigue, int loadedCells)
{
	// No player name, account, IP address, or transfer token in this snapshot.
	char next[sizeof(s_snapshot)];
	snprintf(next, sizeof(next), "cell: %.120s\nfeet: %.2f %.2f %.2f\nhealth: %.1f\nmagicka: %.1f\nfatigue: %.1f\nloaded cells: %d\nmain: %.80s\nstream: %.80s\n",
		cell ? cell : "(none)", x, y, z, health, magicka, fatigue, loadedCells, g_mainAt, g_workerAt);
	memcpy(s_snapshot, next, sizeof(s_snapshot));
}

void bugItCrashAppend(const char* reason)
{
	mkdir(kDir, 0777);
	if (FILE* f = fopen("sdmc:/3ds/chaotic-mw3ds-integration/bug-it/crash.txt", "a"))
	{
		fprintf(f, "[%llu] %s\n%s\n", (unsigned long long)osGetTime(), reason ? reason : "crash", s_snapshot);
		fclose(f);
	}
}

static void appendTail(FILE* dst, const char* label, const char* path, long maxBytes)
{
	FILE* src = fopen(path, "rb");
	if (!src) return;
	if (fseek(src, 0, SEEK_END) != 0) { fclose(src); return; }
	long size = ftell(src);
	if (size < 0) { fclose(src); return; }
	fseek(src, size > maxBytes ? size - maxBytes : 0, SEEK_SET);
	fprintf(dst, "\n--- %s (last %ld bytes) ---\n", label, size > maxBytes ? maxBytes : size);
	char buffer[1024];
	for (long left = size > maxBytes ? maxBytes : size; left > 0; )
	{
		size_t n = fread(buffer, 1, left < (long)sizeof(buffer) ? (size_t)left : sizeof(buffer), src);
		if (!n) break;
		fwrite(buffer, 1, n, dst);
		left -= (long)n;
	}
	fclose(src);
}

static bool sendToLan(const char* reportPath)
{
	// Use the same bounded, authenticated LAN transport as remote QA.
	return remoteAssistUpload(reportPath, "report", 0);
}

bool bugItCaptureLogs(char* outPath, size_t capacity)
{
	const char* paths[] = { "sdmc:/3ds/chaotic-mw3ds-integration/log.txt", "sdmc:/3ds/chaotic-mw3ds-integration/bug-it/crash.txt", "sdmc:/3ds/chaotic-mw3ds-integration/watchdog.txt" };
	bool exists = false;
	for (const auto* path : paths)
		if (FILE* file = fopen(path, "rb")) { exists = true; fclose(file); }
	if (!exists || !outPath || capacity < 80) return false;
	mkdir(kDir, 0777);
	int length = snprintf(outPath, capacity, "%s/logs-%llu.txt", kDir, (unsigned long long)osGetTime());
	if (length <= 0 || (size_t)length >= capacity) return false;
	FILE* file = fopen(outPath, "wb");
	if (!file) return false;
	fputs("MW3DS capture: existing build logs\n", file);
	fprintf(file, "%s\n", s_snapshot);
	appendTail(file, "log", paths[0], 16384);
	appendTail(file, "crash", paths[1], 4096);
	appendTail(file, "watchdog", paths[2], 4096);
	bool ok = ferror(file) == 0;
	return fclose(file) == 0 && ok;
}

bool bugItReport(const char* details, char* outPath, size_t outPathSize, bool* sent)
{
	if (sent) *sent = false;
	if (!outPath || outPathSize < 80) return false;
	mkdir(kDir, 0777);
	unsigned long long stamp = (unsigned long long)osGetTime();
	int n = snprintf(outPath, outPathSize, "%s/report-%llu.txt", kDir, stamp);
	if (n <= 0 || (size_t)n >= outPathSize) return false;
	FILE* f = fopen(outPath, "wb");
	if (!f) return false;
	fprintf(f, "MW3DS Bug It report\nreport id: %llu\n%s\n", stamp, s_snapshot);
	if (details) fprintf(f, "%s\n", details);
	appendTail(f, "log", "sdmc:/3ds/chaotic-mw3ds-integration/log.txt", 16384);
	appendTail(f, "crash", "sdmc:/3ds/chaotic-mw3ds-integration/bug-it/crash.txt", 4096);
	appendTail(f, "watchdog", "sdmc:/3ds/chaotic-mw3ds-integration/watchdog.txt", 4096);
	bool fileOk = ferror(f) == 0;
	fileOk = fclose(f) == 0 && fileOk;
	if (!fileOk) return false;
	char shot[180];
	if (snprintf(shot, sizeof(shot), "%s/shot-%llu.bmp", kDir, stamp) < (int)sizeof(shot))
		strcpy(s_pendingShot, shot); // optional screenshot; captured after the next frame begins
	if (sent) *sent = sendToLan(outPath);
	return true;
}
