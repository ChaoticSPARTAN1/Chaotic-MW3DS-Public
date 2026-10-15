#include "screenshot.h"
#include <3ds.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifndef __3DS__
#include <chrono>
#include <thread>
#endif

namespace {
struct CaptureWrite {
	char path[180] = {};
	unsigned char* data = nullptr;
	size_t size = 0;
	bool saved = false;
	std::atomic<bool> done{false};
#ifdef __3DS__
	Thread thread = nullptr;
#else
	std::thread* thread = nullptr;
#endif
};
CaptureWrite* capture = nullptr;

void writeCapture(void* value)
{
	auto* job = (CaptureWrite*)value;
#ifndef __3DS__
	// Native fixture only: verify that slow storage does not block the caller.
	if (const char* delay = getenv("MW3DS_SCREENSHOT_WRITE_DELAY_MS"))
		std::this_thread::sleep_for(std::chrono::milliseconds(atoi(delay)));
#endif
	FILE* file = fopen(job->path, "wb");
	job->saved = file && fwrite(job->data, job->size, 1, file) == 1;
	if (file) job->saved = fclose(file) == 0 && job->saved;
	free(job->data);
	job->data = nullptr;
	job->done.store(true, std::memory_order_release);
}

bool collect(bool wait)
{
	if (!capture) return false;
#ifdef __3DS__
	if (!wait && !capture->done.load(std::memory_order_acquire)) return false;
	if (R_FAILED(threadJoin(capture->thread, wait ? U64_MAX : 0))) return false;
	threadFree(capture->thread);
#else
	if (!wait && !capture->done.load(std::memory_order_acquire)) return false;
	capture->thread->join();
	delete capture->thread;
#endif
	capture->thread = nullptr;
	return true;
}
}

bool screenshotSaveAsyncStart(const char* path)
{
	if (capture || !path || !*path || strlen(path) >= sizeof(CaptureWrite::path)) return false;
	auto* job = new CaptureWrite;
	if (!screenshotCaptureFull(&job->data, &job->size)) { delete job; return false; }
	strcpy(job->path, path);
#ifdef __3DS__
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	job->thread = threadCreate(writeCapture, job, 16 * 1024, priority + 1, -2, false);
	if (!job->thread) { free(job->data); delete job; return false; }
#else
	try { job->thread = new std::thread(writeCapture, job); }
	catch (...) { free(job->data); delete job; return false; }
#endif
	capture = job;
	return true;
}

bool screenshotSaveAsyncPoll(char* path, size_t capacity, bool* saved)
{
	if (!capture || !path || !saved || strlen(capture->path) >= capacity || !collect(false)) return false;
	strcpy(path, capture->path);
	*saved = capture->saved;
	delete capture;
	capture = nullptr;
	return true;
}

void screenshotSaveAsyncFinish()
{
	if (!capture || !collect(true)) return;
	delete capture;
	capture = nullptr;
}
