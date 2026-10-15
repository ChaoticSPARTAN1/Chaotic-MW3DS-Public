#include "zfile.h"

#include <3ds.h>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <zlib.h>

#include "log.h"

// zlib allocates a state and sliding window independently of the output buffer.
// Moving only the output to linear memory still failed with Z_MEM_ERROR when
// ordinary memory was fragmented. Keep each scratch allocation's owner with it.
struct alignas(std::max_align_t) InflateScratch { bool linear; };

static voidpf inflateAlloc(voidpf opaque, uInt count, uInt size)
{
	const size_t limit = std::numeric_limits<size_t>::max() - sizeof(InflateScratch);
	if (size && count > limit / size) return nullptr;
	const size_t bytes = size_t(count) * size + sizeof(InflateScratch);
	void* memory = malloc(bytes);
	bool linear = false;
	if (!memory && *static_cast<bool*>(opaque))
	{
		memory = linearAlloc(bytes);
		linear = memory != nullptr;
	}
	if (!memory) return nullptr;
	auto* allocation = static_cast<InflateScratch*>(memory);
	allocation->linear = linear;
	return allocation + 1;
}

static void inflateFree(voidpf, voidpf memory)
{
	if (!memory) return;
	auto* allocation = static_cast<InflateScratch*>(memory) - 1;
	if (allocation->linear) linearFree(allocation); else free(allocation);
}

static int inflateBuffer(Bytef* out, uLongf* outLen, const Bytef* input, size_t inputBytes, bool allowLinear)
{
	if (inputBytes > std::numeric_limits<uInt>::max() || *outLen > std::numeric_limits<uInt>::max())
		return Z_BUF_ERROR;
	z_stream stream = {};
	stream.zalloc = inflateAlloc;
	stream.zfree = inflateFree;
	stream.opaque = &allowLinear;
	stream.next_in = const_cast<Bytef*>(input);
	stream.avail_in = static_cast<uInt>(inputBytes);
	stream.next_out = out;
	stream.avail_out = *outLen ? static_cast<uInt>(*outLen) : 1;
	int rc = inflateInit(&stream);
	if (rc != Z_OK) return rc;
	rc = inflate(&stream, Z_FINISH);
	*outLen = stream.total_out;
	inflateEnd(&stream);
	return rc == Z_STREAM_END ? Z_OK : rc == Z_NEED_DICT ? Z_DATA_ERROR : rc;
}

size_t zDecodedBytes(const char* path)
{
	FILE* file = fopen(path, "rb");
	if (!file) return 0;
	unsigned char header[8] = {};
	const size_t got = fread(header, 1, sizeof(header), file);
	size_t bytes = 0;
	if (got == sizeof(header) && !memcmp(header, "MWZ1", 4))
	{
		u32 decoded = 0;
		memcpy(&decoded, header + 4, 4);
		bytes = decoded;
	}
	else if (!fseek(file, 0, SEEK_END))
	{
		const long length = ftell(file);
		if (length > 0) bytes = (size_t)length;
	}
	fclose(file);
	return bytes;
}

static char* zreadAllImpl(const char* path, size_t* sizeOut, bool allowLinear, bool* usedLinear, bool preferLinearOutput = false)
{
	if (usedLinear)
		*usedLinear = false;
	FILE* f = fopen(path, "rb");
	if (!f)
		return nullptr;
	fseek(f, 0, SEEK_END);
	long fileSize = ftell(f);
	fseek(f, 0, SEEK_SET);
	char* raw = (char*)malloc(fileSize + 1);
	bool rawLinear = false;
	if (!raw && allowLinear)
	{
		raw = (char*)linearAlloc(fileSize + 1);
		rawLinear = raw != nullptr;
		if (rawLinear)
			logf("zfile: linear input for %s (%ld bytes)", path, fileSize);
	}
	if (!raw)
	{
		logf("zfile: cannot allocate input for %s (%ld bytes)", path, fileSize);
		fclose(f);
		return nullptr;
	}
	size_t got = fread(raw, 1, fileSize, f);
	fclose(f);
	raw[got] = 0;
	if (got < 8 || memcmp(raw, "MWZ1", 4) != 0)
	{
		if (sizeOut)
			*sizeOut = got;
		if (usedLinear)
			*usedLinear = rawLinear;
		return raw;
	}
	u32 size;
	memcpy(&size, raw + 4, 4);
	char* out = preferLinearOutput ? (char*)linearAlloc(size + 1) : (char*)malloc(size + 1);
	bool linear = preferLinearOutput && out;
	if (!out && allowLinear)
	{
		out = preferLinearOutput ? (char*)malloc(size + 1) : (char*)linearAlloc(size + 1);
		linear = out != nullptr && !preferLinearOutput;
	}
	uLongf outLen = size;
	int rc = out ? inflateBuffer((Bytef*)out, &outLen, (const Bytef*)raw + 8, got - 8, allowLinear) : Z_MEM_ERROR;
	if (rc == Z_MEM_ERROR && allowLinear && !linear)
	{
		free(out);
		out = (char*)linearAlloc(size + 1);
		linear = out != nullptr;
		outLen = size;
		rc = out ? inflateBuffer((Bytef*)out, &outLen, (const Bytef*)raw + 8, got - 8, allowLinear) : Z_MEM_ERROR;
	}
	if (rawLinear) linearFree(raw); else free(raw);
	if (rc != Z_OK || outLen != size)
	{
		logf("zfile: %s: inflate failed (%d)", path, rc);
		if (linear) linearFree(out); else free(out);
		return nullptr;
	}
	out[size] = 0;
	if (linear)
	{
		logf("zfile: linear inflate for %s (%lu bytes)", path, (unsigned long)size);
		if (usedLinear) *usedLinear = true;
	}
	if (sizeOut)
		*sizeOut = size;
	return out;
}

char* zreadAll(const char* path, size_t* sizeOut)
{
	return zreadAllImpl(path, sizeOut, false, nullptr);
}

char* zreadAllPreferLinear(const char* path, size_t* sizeOut, bool* usedLinear)
{
	return zreadAllImpl(path, sizeOut, true, usedLinear, true);
}

// fmemopen doesn't own its buffer: remember which buffer belongs to which stream
struct OpenBuffer { char* data; bool linear; size_t bytes; };
static std::map<FILE*, OpenBuffer> s_buffers;
static LightLock s_lock = 1;         // unlocked (LightLock_Init sets 1)

FILE* zopen(const char* path, bool preferLinear)
{
	size_t size = 0;
	bool linear = false;
	char* data = zreadAllImpl(path, &size, true, &linear, preferLinear);
	if (!data)
		return nullptr;
	FILE* f = fmemopen(data, size ? size : 1, "rb");
	if (!f)
	{
		logf("zfile: fmemopen failed for %s (%lu bytes)", path, (unsigned long)size);
		if (linear) linearFree(data); else free(data);
		return nullptr;
	}
	LightLock_Lock(&s_lock);
	s_buffers[f] = {data, linear, size + 1};
	LightLock_Unlock(&s_lock);
	return f;
}

void zclose(FILE* f)
{
	if (!f)
		return;
	fclose(f);
	LightLock_Lock(&s_lock);
	auto it = s_buffers.find(f);
	if (it != s_buffers.end())
	{
		if (it->second.linear) linearFree(it->second.data); else free(it->second.data);
		s_buffers.erase(it);
	}
	LightLock_Unlock(&s_lock);
}

// Debug: streams opened with zopen and not yet closed (each holds its whole inflated file)
int zOpenCount()
{
	LightLock_Lock(&s_lock);
	int n = (int)s_buffers.size();
	LightLock_Unlock(&s_lock);
	return n;
}

size_t zLinearBytes()
{
	LightLock_Lock(&s_lock);
	size_t bytes = 0;
	for (const auto& row : s_buffers)
		if (row.second.linear) bytes += row.second.bytes;
	LightLock_Unlock(&s_lock);
	return bytes;
}
