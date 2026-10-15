#pragma once

#include <cstddef>
#include <vector>

#ifdef __3DS__
#include <new>

// CPU-only arrays share the regular and extended linear heaps, keeping working
// space for scripts and a graphics/audio margin.
void* cpuAllocate(size_t bytes);
void cpuDeallocate(void* memory);
template<class T> struct CpuAllocator
{
	using value_type = T;
	CpuAllocator() = default;
	template<class U> CpuAllocator(const CpuAllocator<U>&) noexcept {}
	T* allocate(size_t count)
	{
		if (count > size_t(-1) / sizeof(T))
			return static_cast<T*>(::operator new(size_t(-1)));
		return static_cast<T*>(cpuAllocate(count * sizeof(T)));
	}
	void deallocate(T* memory, size_t) noexcept { cpuDeallocate(memory); }
	template<class U> bool operator==(const CpuAllocator<U>&) const noexcept { return true; }
	template<class U> bool operator!=(const CpuAllocator<U>&) const noexcept { return false; }
};
template<class T> using CpuArray = std::vector<T, CpuAllocator<T>>;
#else
template<class T> using CpuArray = std::vector<T>;
#endif

size_t cpuLinearBytes();
size_t cpuLinearAllocationBytes(const void* memory);
