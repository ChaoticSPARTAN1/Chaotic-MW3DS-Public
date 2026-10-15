#pragma once
#include <cstdint>
#include <cstdio>

// One real bottom-LCD touch, independent of controller axes. Physical input
// takes over immediately and stale network samples never keep a finger held.
class RemoteTouch {
public:
    bool receive(const char* payload, uint64_t now)
    {
        int nextX, nextY, down; char trailing;
        if (!payload || sscanf(payload, "x=%d,y=%d,down=%d%c", &nextX, &nextY, &down, &trailing) != 3
            || nextX < 0 || nextX > 319 || nextY < 0 || nextY > 239 || down < 0 || down > 1) return false;
        x = nextX; y = nextY; held = down != 0; expires = now + 900;
        return true;
    }
    void reset() { held = false; expires = 0; }
    bool sample(uint64_t now, bool physicalInput, bool enabled, int* outX, int* outY)
    {
        if (physicalInput || !enabled || now >= expires) reset();
        if (!held) return false;
        *outX = x; *outY = y; return true;
    }
private:
    int x = 0, y = 0;
    bool held = false;
    uint64_t expires = 0;
};
