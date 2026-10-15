#pragma once

#include <3ds.h>
#include <cstddef>
struct PlayerInput;

// Enabled only by a private, SD-local receiver.cfg with session=on.
// All calls run on the game thread. PC-initiated mode opens a paired,
// one-boot listener on the 3DS Wi-Fi address only.
struct RemoteAssistAction
{
	enum Kind { NONE, CONSOLE, INPUT, SCREENSHOT, STREAM, REPORT, TOUCH } kind = NONE;
	unsigned id = 0;
	char text[128] = {};
	u32 keys = 0;
	int frames = 0;
	float moveX = 0, moveY = 0, lookX = 0, lookY = 0;
};

void remoteAssistPoll(unsigned long long nowMs, RemoteAssistAction* action);
void remoteAssistResult(unsigned id, const char* result);
bool remoteAssistUpload(const char* path, const char* kind, unsigned id);
bool remoteAssistUploadBuffer(const unsigned char* data, size_t size, const char* kind);
void remoteAssistKeys(u32 physicalDown, u32 physicalHeld, u32* down, u32* held, u32* up);
void remoteAssistPlayerInput(PlayerInput* input);
bool remoteAssistEnabled();
bool remoteAssistConfigured();
bool remoteAssistReverse();
// 0 off, 1 armed/waiting, 2 connected, 3 failed or stopped.
int remoteAssistLinkState();
// Short, non-secret state for the in-game Bug It notification.
const char* remoteAssistStatus();
bool remoteAssistServer(char* out, size_t capacity);
bool remoteAssistSetHost(const char* host);
bool remoteAssistSetEnabled(bool enabled);
bool remoteAssistTestConnection();
int remoteAssistEventCount();
const char* remoteAssistEvent(int index); // oldest first; no address or token
void remoteAssistRecordLocalConsole(const char* command);
void remoteAssistShutdown(); // close active file and sockets before filesystem shutdown
// One latest timing sample; queued only for an enabled reverse PC link.
void remoteAssistTiming(float fps, float workMs, float cpuMs, float gpuMs, unsigned linearFreeKb, unsigned heapUsedKb);
void remoteAssistTouch(u32 physicalHeld, touchPosition* position, bool* touching);
