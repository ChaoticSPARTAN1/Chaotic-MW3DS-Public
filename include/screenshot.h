#pragma once
#include <cstddef>

// Saves both screens as one 400x480 24-bit BMP (top screen above bottom).
// Call right after C3D_FrameBegin so the last frame's transfers are done.
bool screenshotSave(const char* path);
// Copies the current full frame; the caller owns the complete BMP allocation.
bool screenshotCaptureFull(unsigned char** data, size_t* size);
// One remote full capture at a time. Frame copying stays on the render thread;
// writing to SD happens in a worker. Poll consumes the completed job.
bool screenshotSaveAsyncStart(const char* path);
bool screenshotSaveAsyncPoll(char* path, size_t capacity, bool* saved);
void screenshotSaveAsyncFinish();
// Allocates a 200x240 two-screen BMP for the private live preview; caller frees it.
bool screenshotCapturePreview(unsigned char** data, size_t* size);
// Compress a preview BMP for the remote stream. The caller owns the result.
bool screenshotCompressPreview(const unsigned char* bmp, size_t bmpSize, unsigned char** data, size_t* size);
