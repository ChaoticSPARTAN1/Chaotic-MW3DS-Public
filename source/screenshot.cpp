#include "screenshot.h"

#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <zlib.h>

static const int kImgW = 400, kImgH = 480, kRowBytes = kImgW * 3;
static const int kPreviewW = 200, kPreviewH = 240, kPreviewRowBytes = kPreviewW * 3;

// Framebuffers are stored rotated: column-major, 240 pixels per column,
// bottom-to-top. Converts screen pixel (x, y) to BMP BGR bytes.
static void readPixel(const u8* fb, GSPGPU_FramebufferFormat fmt, int x, int y, u8* out)
{
	int idx = x * 240 + (239 - y);
	switch (fmt)
	{
	case GSP_RGBA8_OES:
		out[0] = fb[idx * 4 + 1]; out[1] = fb[idx * 4 + 2]; out[2] = fb[idx * 4 + 3];
		break;
	case GSP_BGR8_OES:
		out[0] = fb[idx * 3 + 0]; out[1] = fb[idx * 3 + 1]; out[2] = fb[idx * 3 + 2];
		break;
	case GSP_RGB565_OES:
	{
		u16 p = ((const u16*)fb)[idx];
		out[0] = (p & 0x1F) << 3; out[1] = ((p >> 5) & 0x3F) << 2; out[2] = (p >> 11) << 3;
		break;
	}
	case GSP_RGB5_A1_OES:
	{
		u16 p = ((const u16*)fb)[idx];
		out[0] = ((p >> 1) & 0x1F) << 3; out[1] = ((p >> 6) & 0x1F) << 3; out[2] = (p >> 11) << 3;
		break;
	}
	default:
		out[0] = out[1] = out[2] = 0xFF;
		break;
	}
}

static void blitScreen(u8* img, gfxScreen_t screen, int w, int yOffset, int xOffset)
{
	const u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, nullptr, nullptr);
	GSPGPU_FramebufferFormat fmt = gfxGetScreenFormat(screen);
	for (int y = 0; y < 240; y++)
	{
		// BMP rows are stored bottom-up
		u8* row = img + (kImgH - 1 - (y + yOffset)) * kRowBytes;
		for (int x = 0; x < w; x++)
			readPixel(fb, fmt, x, y, row + (x + xOffset) * 3);
	}
}

static void put16(u8* p, u16 v) { p[0] = v; p[1] = v >> 8; }
static void put32(u8* p, u32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void bmpHeader(u8* header, int width, int height)
{
	const u32 imgBytes = width * height * 3;
	header[0] = 'B'; header[1] = 'M';
	put32(header + 2, 54 + imgBytes);
	put32(header + 10, 54);
	put32(header + 14, 40);
	put32(header + 18, width);
	put32(header + 22, height);
	put16(header + 26, 1);
	put16(header + 28, 24);
	put32(header + 34, imgBytes);
}

bool screenshotCaptureFull(unsigned char** data, size_t* size)
{
	if (!data || !size) return false;
	*data = nullptr; *size = 0;
	const u32 imgBytes = kRowBytes * kImgH;
	u8* img = (u8*)calloc(1, 54 + imgBytes);
	if (!img)
		return false;
	bmpHeader(img, kImgW, kImgH);
	blitScreen(img + 54, GFX_TOP, 400, 0, 0);
	blitScreen(img + 54, GFX_BOTTOM, 320, 240, 40);
	*data = img; *size = 54 + imgBytes;
	return true;
}

bool screenshotSave(const char* path)
{
	u8* img = nullptr; size_t size = 0;
	if (!screenshotCaptureFull(&img, &size)) return false;
	FILE* f = fopen(path, "wb");
	bool ok = f && fwrite(img, size, 1, f) == 1;
	if (f)
		ok = fclose(f) == 0 && ok;
	free(img);
	return ok;
}

bool screenshotCapturePreview(unsigned char** data, size_t* size)
{
	if (!data || !size) return false;
	*data = nullptr;
	*size = 0;
	constexpr size_t imageBytes = kPreviewRowBytes * kPreviewH;
	u8* bmp = (u8*)calloc(1, 54 + imageBytes);
	if (!bmp) return false;
	bmpHeader(bmp, kPreviewW, kPreviewH);
	for (int screen = 0; screen < 2; ++screen)
	{
		gfxScreen_t which = screen ? GFX_BOTTOM : GFX_TOP;
		const u8* fb = gfxGetFramebuffer(which, GFX_LEFT, nullptr, nullptr);
		GSPGPU_FramebufferFormat fmt = gfxGetScreenFormat(which);
		const int width = screen ? 160 : 200;
		const int xOffset = screen ? 20 : 0;
		for (int y = 0; y < 120; ++y)
		{
			u8* row = bmp + 54 + (kPreviewH - 1 - (y + screen * 120)) * kPreviewRowBytes;
			for (int x = 0; x < width; ++x)
				readPixel(fb, fmt, x * 2, y * 2, row + (x + xOffset) * 3);
		}
	}
	*data = bmp;
	*size = 54 + imageBytes;
	return true;
}

bool screenshotCompressPreview(const unsigned char* bmp, size_t bmpSize, unsigned char** data, size_t* size)
{
	if (!data || !size) return false;
	*data = nullptr;
	*size = 0;
	if (!bmp || bmpSize != 54 + (size_t)kPreviewRowBytes * kPreviewH || bmp[0] != 'B' || bmp[1] != 'M')
		return false;
	// The preview has already been halved spatially. RGB565 preserves its
	// visible detail while cutting both the Wi-Fi payload and compression work.
	constexpr size_t pixels = (size_t)kPreviewW * kPreviewH;
	constexpr size_t rawBytes = pixels * sizeof(u16);
	u8* rgb565 = (u8*)malloc(rawBytes);
	if (!rgb565) return false;
	const u8* source = bmp + 54;
	for (size_t i = 0; i < pixels; ++i)
	{
		u8 blue = source[i * 3], green = source[i * 3 + 1], red = source[i * 3 + 2];
		u16 value = (u16)(((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3));
		put16(rgb565 + i * 2, value);
	}
	uLongf bound = compressBound((uLong)rawBytes);
	u8* packed = (u8*)malloc(8 + bound);
	if (!packed) { free(rgb565); return false; }
	memcpy(packed, "MWZ2", 4);
	put32(packed + 4, (u32)rawBytes);
	uLongf used = bound;
	int result = compress2(packed + 8, &used, rgb565, (uLong)rawBytes, Z_BEST_SPEED);
	free(rgb565);
	if (result != Z_OK || used + 8 >= bmpSize)
	{
		free(packed);
		return false;
	}
	*data = packed;
	*size = used + 8;
	return true;
}
