#include "incremental_checksum.h"
#include <cassert>
#include <cstdio>
#include <vector>

static std::uint32_t reference(const std::vector<std::uint32_t>& data)
{
	std::uint32_t h = 2166136261u;
	for (auto word : data) h = (h ^ word) * 16777619u;
	return h;
}

static std::uint32_t scan(IncrementalChecksum& check, const std::vector<std::uint32_t>& data, std::size_t budget)
{
	std::uint32_t result = 0;
	std::size_t calls = 0;
	for (;;)
	{
		auto before = check.position;
		bool done = check.step(data.data(), data.size(), budget, &result);
		++calls;
		if (done)
		{
			assert(data.size() - before <= budget);
			assert(check.position == 0);
			assert(calls == (data.size() + budget - 1) / budget);
			return result;
		}
		assert(check.position - before <= budget);
		assert(calls <= data.size());
	}
}

int main()
{
	std::vector<std::uint32_t> texture(524289); // 2 MiB plus a partial final block
	for (std::size_t i = 0; i < texture.size(); ++i) texture[i] = (std::uint32_t)(i * 65537u);
	IncrementalChecksum check;
	const auto baseline = reference(texture);
	assert(scan(check, texture, 2048) == baseline);
	for (std::size_t where : {std::size_t(0), std::size_t(2047), std::size_t(2048), texture.size() - 1})
	{
		texture[where] ^= 0x80;
		assert(scan(check, texture, 2048) != baseline);
		texture[where] ^= 0x80;
		assert(scan(check, texture, 2048) == baseline);
	}
	std::uint32_t result = 123;
	assert(!check.step(nullptr, 0, 2048, &result));
	assert(!check.step(texture.data(), texture.size(), 0, &result));
	assert(check.position == 0 && result == 123);
	check.step(texture.data(), texture.size(), 20, &result);
	check.reset(); // replacing/freeing a theme must discard the partial old pass
	std::vector<std::uint32_t> replacement = {1, 2, 3};
	assert(scan(check, replacement, 1) == reference(replacement));
	std::puts("PASS: bounded checksum reads, partial blocks, repeated scans, corruption detection, theme reset");
}
