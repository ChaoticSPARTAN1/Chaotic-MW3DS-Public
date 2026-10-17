#pragma once
#include <cstddef>
#include <cstdint>

// Immutable texture checks spread across frames, with a strict read budget.
// Loading establishes the full checksum; a completed pass checks that baseline.
struct IncrementalChecksum
{
	std::size_t position = 0;
	std::uint32_t hash = 2166136261u;
	void reset() { position = 0; hash = 2166136261u; }
	bool step(const std::uint32_t* words, std::size_t count, std::size_t budget, std::uint32_t* completed)
	{
		if (!count || !budget) return false;
		if (position > count) reset();
		std::size_t remaining = count - position;
		std::size_t end = position + (remaining < budget ? remaining : budget);
		while (position < end) hash = (hash ^ words[position++]) * 16777619u;
		if (position != count) return false;
		*completed = hash;
		reset();
		return true;
	}
};
