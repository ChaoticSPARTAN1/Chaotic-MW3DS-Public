// Exercise the actual reader with failed ordinary allocations, without game data.
#include <3ds.h>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>
#include <zlib.h>
#include "log.h"
#include "zfile.h"

static bool failRegular = false, failLinear = false;
static int linearLive = 0, linearCalls = 0, checks = 0, linearBudget = -1;
static void* readerMalloc(size_t bytes) { return failRegular ? nullptr : malloc(bytes); }
extern "C" void* test_zlib_malloc(size_t bytes) { return readerMalloc(bytes); }
extern "C" void test_zlib_free(void* memory) { free(memory); }
static void* readerLinear(size_t bytes)
{
	if (failLinear || linearBudget == 0) return nullptr;
	void* memory = malloc(bytes);
	if (memory) { ++linearLive; ++linearCalls; if (linearBudget > 0) --linearBudget; }
	return memory;
}
static void readerLinearFree(void* memory)
{
	if (memory) { --linearLive; free(memory); }
}
#define malloc readerMalloc
#define linearAlloc readerLinear
#define linearFree readerLinearFree
#include "../../source/zfile.cpp"
#undef malloc
#undef linearAlloc
#undef linearFree

#define CHECK(condition) do { ++checks; if (!(condition)) { fprintf(stderr, "FAIL: %s\n", #condition); return 1; } } while (0)

static bool writeFixture(const char* path, const std::vector<unsigned char>& bytes, bool corrupt = false,
	bool truncate = false, int sizeAdjust = 0)
{
	uLongf compressedSize = compressBound(bytes.size());
	std::vector<unsigned char> compressed(compressedSize);
	if (compress(compressed.data(), &compressedSize, bytes.data(), bytes.size()) != Z_OK) return false;
	if (corrupt) compressed[compressedSize - 1] ^= 0xff;
	FILE* file = fopen(path, "wb");
	if (!file) return false;
	const u32 size = bytes.size() + sizeAdjust;
	fwrite("MWZ1", 1, 4, file);
	fwrite(&size, 4, 1, file);
	fwrite(compressed.data(), 1, compressedSize - (truncate ? 3 : 0), file);
	return fclose(file) == 0;
}

int main()
{
	const char* path = "build/zfile-scratch-fixture.mwz";
	std::vector<unsigned char> bytes(98317);
	for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = (i * 37 + i / 257) & 255;
	CHECK(writeFixture(path, bytes));
	size_t size = 0;
	char* data = zreadAll(path, &size);
	CHECK(data && size == bytes.size() && !memcmp(data, bytes.data(), size) && data[size] == 0);
	free(data);
	CHECK(linearCalls == 0 && linearLive == 0);

	failRegular = true;
	bool linear = false;
	data = zreadAllPreferLinear(path, &size, &linear);
	CHECK(data && linear && size == bytes.size() && !memcmp(data, bytes.data(), size));
	CHECK(linearCalls >= 3 && linearLive == 1); // raw + output + inflater state; only output remains
	readerLinearFree(data);
	CHECK(linearLive == 0);
	CHECK(zreadAll(path) == nullptr); // its public free() ownership contract remains ordinary memory
	failLinear = true;
	CHECK(zreadAllPreferLinear(path, &size, &linear) == nullptr && linearLive == 0);
	failLinear = false;
	linearBudget = 2; // Input and output succeed; inflater scratch cannot allocate.
	CHECK(zreadAllPreferLinear(path, &size, &linear) == nullptr && linearLive == 0);
	linearBudget = -1;
	failRegular = false;

	CHECK(writeFixture(path, {}));
	data = zreadAll(path, &size);
	CHECK(data && size == 0 && data[0] == 0);
	free(data);
	CHECK(writeFixture(path, bytes, true));
	failRegular = true;
	CHECK(zreadAllPreferLinear(path, &size, &linear) == nullptr && linearLive == 0);
	failRegular = false;
	CHECK(writeFixture(path, bytes, false, true));
	CHECK(zreadAll(path) == nullptr && linearLive == 0);
	CHECK(writeFixture(path, bytes, false, false, 1));
	CHECK(zreadAll(path) == nullptr && linearLive == 0);
	CHECK(writeFixture(path, bytes, false, false, -1));
	CHECK(zreadAll(path) == nullptr && linearLive == 0);
	CHECK(remove(path) == 0);
	printf("PASS: %d compressed reader checks\n", checks);
}
