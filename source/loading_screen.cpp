#include "loading_screen.h"
#include "game.h"
#include "linear.h"
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <string>

static std::vector<ArtRef> s_pictures;
static std::string s_directory, s_title;
static unsigned s_nextPicture = 0;
static int s_picture = -1;

void loadingArtPrepare(const char* dataDir)
{
	const std::string directory = dataDir ? dataDir : "";
	uiArtDirectory(directory.c_str());
	if (directory == s_directory) return;
	s_directory = directory;
	s_pictures.clear();
	s_title.clear();
	s_picture = -1;
	s_nextPicture = 0;
	// Converted splashes are all 400 x 240, so no game.json parse is needed
	// before the first loading frame. The full catalog replaces this after load.
	DIR* folder = opendir((directory + "/art/splash").c_str());
	if (!folder) return;
	while (dirent* entry = readdir(folder))
	{
		std::string name = entry->d_name;
		if (name.size() <= 4 || name.substr(name.size() - 4) != ".t3x" || name[0] == '.') continue;
		ArtRef picture;
		picture.file = "art/splash/" + name;
		picture.w = 400;
		picture.h = 240;
		s_pictures.push_back(std::move(picture));
	}
	closedir(folder);
	std::sort(s_pictures.begin(), s_pictures.end(), [](const ArtRef& a, const ArtRef& b) { return a.file < b.file; });
}

void loadingArtCatalog(const std::vector<ArtRef>& pictures)
{
	s_pictures = pictures;
	s_picture = -1;
}

LoadingArtwork loadingScreenDraw(C3D_RenderTarget* top, C3D_RenderTarget* bottom,
	const char* title, const char* detail, float seconds, int step, const char* stage)
{
	LoadingArtwork artwork;
	UiInput none = {};
	uiBeginFrame(none);
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	linearRetire();
	C2D_Prepare();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C2D_TargetClear(top, C2D_Color32(24, 18, 11, 255));
	C2D_SceneBegin(top);
	if (!s_pictures.empty())
	{
		if (s_title != title || s_picture < 0 || s_picture >= (int)s_pictures.size())
		{
			s_title = title;
			// Presentation must not consume the random numbers used by gameplay.
			s_picture = s_nextPicture++ % s_pictures.size();
		}
		const ArtRef& picture = s_pictures[s_picture];
		artwork.top = uiArt(picture.file, picture.w, picture.h, 0, 0, 400, 240);
	}
	if (!artwork.top)
		uiTextCentered(200, 100, 0.8f, C2D_Color32(230, 210, 165, 255), "Morrowind");
	// Draw every piece of information after its background, on a separate strip.
	uiRect(0, 204, 400, 36, C2D_Color32(0, 0, 0, 200));
	uiTextCentered(200, 212, 0.5f, C2D_Color32(245, 235, 210, 255), title);

	C2D_TargetClear(bottom, C2D_Color32(211, 191, 149, 255));
	C2D_SceneBegin(bottom);
	// Only the blank paper in the scroll's middle: no illustration or rolled ends.
	artwork.paper = uiArtRegion("art/book/scroll.t3x", 320, 232, 32, 32, 256, 168,
		0, 0, 320, 240);
	const u32 ink = C2D_Color32(39, 27, 16, 255);
	const u32 muted = C2D_Color32(75, 53, 31, 255);
	uiTextCentered(160, 28, 0.5f, muted, "Chaotic MW3DS");
	if (seconds >= 0.0f)
	{
		char elapsed[32];
		snprintf(elapsed, sizeof(elapsed), "%.0f s", seconds);
		uiTextCentered(160, 54, 0.45f, muted, elapsed);
	}
	if (stage)
	{
		uiTextCentered(160, 78, 0.44f, ink, stage);
		uiRect(20, 105, 280, 14, muted);
		uiRect(22, 107, 276, 10, C2D_Color32(226, 208, 167, 255));
		uiRect(22, 107, 276.0f * fmaxf(0.0f, fminf(1.0f, step / 7.0f)), 10, muted);
		uiTextCentered(160, 124, 0.38f, muted, "Step " + std::to_string(step) + " of 7");
	}
	if (detail)
	{
		float y = stage ? 149 : 110;
		for (const std::string& line : uiWrap(detail, 300, 0.42f))
		{
			uiText(10, y, 0.42f, ink, line);
			y += uiLineHeight(0.42f);
			if (y > 220) break;
		}
	}
	C3D_FrameEnd(0);
	return artwork;
}
