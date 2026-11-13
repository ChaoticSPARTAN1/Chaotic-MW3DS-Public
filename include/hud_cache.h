#pragma once

#include <citro2d.h>
#include <string>

struct Session;

// Two opaque strips of the bottom HUD. Owns one VRAM texture and render target.
class HudChromeCache
{
public:
	HudChromeCache() = default;
	~HudChromeCache();
	HudChromeCache(const HudChromeCache&) = delete;
	HudChromeCache& operator=(const HudChromeCache&) = delete;

	bool prepare(const Session& session);
	bool draw();
	void invalidate() { valid = false; }

private:
	C3D_Tex texture{};
	C3D_RenderTarget* target = nullptr;
	bool attempted = false, valid = false;
	std::string name, race, characterClass;
	unsigned tabs = 0;
};
