#include "viewmodel.h"
#include <cstdio>

static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (0)

int main()
{
	ViewModel view;
	FpPiece first, second;
	C3D_Tex texture = {};
	CHECK(C3D_TexInit(&texture, 16, 16, GPU_RGBA8));
	first.textures.push_back(&texture);
	view.pieces["first"] = &first;
	const size_t owned = view.linearBytes();
	CHECK(owned == C3D_TexCalcTotalSize(texture.size, texture.maxLevel));
	first.textures.push_back(&texture);
	second.textures.push_back(&texture);
	view.pieces["second"] = &second;
	CHECK(view.linearBytes() == owned); // aliased mesh and piece references own one texture
	void* unaccounted = linearAlloc(65536);
	CHECK(unaccounted != nullptr);
	CHECK(view.linearBytes() == owned); // unrelated retained memory cannot inflate the allowance
	linearFree(unaccounted);
	view.pieces.clear();
	CHECK(view.linearBytes() == 0);
	C3D_TexDelete(&texture);
	std::printf("PASS: %d first-person retention checks\n", checks);
}
