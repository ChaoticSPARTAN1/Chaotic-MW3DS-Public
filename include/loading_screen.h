#pragma once

#include <citro3d.h>
#include <vector>

struct ArtRef;
struct LoadingArtwork { bool top = false, paper = false; };

// Available before game records and the full UI theme have loaded.
void loadingArtPrepare(const char* dataDir);
void loadingArtCatalog(const std::vector<ArtRef>& pictures);
LoadingArtwork loadingScreenDraw(C3D_RenderTarget* top, C3D_RenderTarget* bottom,
	const char* title, const char* detail = nullptr, float seconds = -1.0f,
	int step = 0, const char* stage = nullptr);
