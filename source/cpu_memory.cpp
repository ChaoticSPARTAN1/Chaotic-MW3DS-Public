#include "cpu_memory.h"

#ifdef __3DS__
#include <3ds.h>
#include <cstdlib>
#include <malloc.h>
#include "linear.h"
#include "log.h"
extern "C" u32 __ctru_heap_size, __ctru_linear_heap, __ctru_linear_heap_size;
static u32 s_cpuLinearBytes = 0;

static void* tryLinear(size_t bytes)
{
	void* linear = nullptr;
	if (__ctru_linear_heap_size > 32u * 1024 * 1024)
	{
		LinearGuard guard;
		if ((uint64_t)linearSpaceFree() >= (uint64_t)bytes + 8 * 1024 * 1024)
			linear = lockedLinearAlloc(bytes);
		if (linear) __sync_add_and_fetch(&s_cpuLinearBytes, linearGetSize(linear));
	}
	return linear;
}

void* cpuAllocate(size_t bytes)
{
	// Leave regular working space for scripts, reference parsing and smaller
	// containers, instead of waiting until every large contiguous hole is gone.
	// Medium animation arrays also accumulate across the shared skeleton cache.
	const size_t regularWorking = 16u * 1024 * 1024;
	bool preferLinear = bytes >= 4 * 1024 && __ctru_heap_size > regularWorking
		&& (size_t)mallinfo().uordblks >= __ctru_heap_size - regularWorking;
	void* linear = preferLinear ? tryLinear(bytes) : nullptr;
	if (!linear)
	{
		if (void* memory = malloc(bytes)) return memory;
		linear = tryLinear(bytes);
	}
	if (linear)
	{
		logf("cpu memory: linear array %lu bytes (%lu KB free)",
			(unsigned long)bytes, (unsigned long)(linearSpaceFree() / 1024));
		return linear;
	}
	// Retain the existing new-handler behavior when neither pool can fit it.
	return ::operator new(bytes);
}

void cpuDeallocate(void* memory)
{
	if (!memory) return;
	if ((uintptr_t)memory - __ctru_linear_heap < __ctru_linear_heap_size)
	{
		LinearGuard guard;
		__sync_sub_and_fetch(&s_cpuLinearBytes, linearGetSize(memory));
		linearFree(memory);
	}
	else
		free(memory);
}
#endif

size_t cpuLinearBytes()
{
#ifdef __3DS__
	return __sync_add_and_fetch(&s_cpuLinearBytes, 0);
#else
	return 0;
#endif
}

size_t cpuLinearAllocationBytes(const void* memory)
{
#ifdef __3DS__
	if (memory && (uintptr_t)memory - __ctru_linear_heap < __ctru_linear_heap_size)
	{
		LinearGuard guard;
		return linearGetSize(const_cast<void*>(memory));
	}
#endif
	return 0;
}
