#ifdef __3DS__

#include "hud_cache.h"
#include "session.h"

namespace
{
constexpr int kTextureWidth = 512, kTextureHeight = 64;
constexpr int kHudWidth = 320, kHeadingHeight = 22;
constexpr int kTabsY = 208, kTabsHeight = 28, kTabsTextureY = 32;
}

HudChromeCache::~HudChromeCache()
{
	if (!target) return;
	C3D_RenderTargetDelete(target); // waits for the last GPU use before freeing the texture
	C3D_TexDelete(&texture);
}

bool HudChromeCache::prepare(const Session& session)
{
	if (!attempted)
	{
		attempted = true;
		if (C3D_TexInitVRAM(&texture, kTextureWidth, kTextureHeight, GPU_RGBA8))
		{
			target = C3D_RenderTargetCreateFromTex(&texture, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
			if (!target) C3D_TexDelete(&texture);
			else
			{
				C3D_TexSetFilter(&texture, GPU_NEAREST, GPU_NEAREST);
				C3D_TexSetWrap(&texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
			}
		}
	}
	if (!target) return false;

	const PlayerStats& stats = session.w.stats;
	const unsigned enabled = session.hudTabs();
	if (valid && tabs == enabled && name == stats.name && race == stats.race && characterClass == stats.cls)
		return true;

	C2D_TargetClear(target, C2D_Color32(10, 8, 6, 255));
	C2D_SceneBegin(target);
	// Blend the artwork against the HUD background while keeping the cached strips opaque.
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
	session.drawHudHeading();
	C2D_Flush();
	C2D_ViewTranslate(0, kTabsTextureY - kTabsY);
	session.drawHudTabs(enabled);
	C2D_Flush();
	C2D_ViewReset();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
		GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);

	name = stats.name;
	race = stats.race;
	characterClass = stats.cls;
	tabs = enabled;
	return valid = true;
}

bool HudChromeCache::draw()
{
	const auto strip = [this](int y, int height, int screenY) {
		const Tex3DS_SubTexture sub{ kHudWidth, (u16)height, 0.0f, 1.0f - float(y) / kTextureHeight,
			float(kHudWidth) / kTextureWidth, 1.0f - float(y + height) / kTextureHeight };
		return C2D_DrawImageAt({&texture, &sub}, 0, screenY, 0.5f);
	};
	return strip(0, kHeadingHeight, 0) && strip(kTabsTextureY, kTabsHeight, kTabsY);
}

#endif
