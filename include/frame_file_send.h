#pragma once
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdint>

// A full capture is one wire message, sent over several game frames. The I/O
// implementation is nonblocking; a backpressured peer yields immediately.
struct FrameFileIo {
	virtual ~FrameFileIo() = default;
	virtual uint64_t timeMs() = 0;
	virtual int write(const char* data, size_t size) = 0; // 0 wait, -1 error
	virtual bool finishWrite() = 0;
	virtual int acknowledge() = 0; // 0 wait, 1 consumed/closed, -1 error
};

class FrameFileSend {
public:
	enum class Result { Pending, Complete, Failed };
	static constexpr size_t kFrameBytes = 64 * 1024;
	~FrameFileSend() { reset(); }
	bool active() const { return file != nullptr; }
	void reset() { if (file) fclose(file); file = nullptr; }
	bool start(FILE* input, const char* prefix, size_t bytes, uint64_t now)
	{
		if (active() || !input || !prefix || !bytes || strlen(prefix) >= sizeof(header)) return false;
		file = input; strcpy(header, prefix); headerSize = strlen(header); headerSent = 0;
		remaining = bytes; chunkSize = chunkSent = 0; ack = false;
		started = progressed = now;
		return true;
	}
	Result tick(FrameFileIo& io)
	{
		if (!active()) return Result::Failed;
		const auto begin = io.timeMs();
		if (begin - started > 30000 || begin - progressed > (ack ? 1000u : 5000u)) return fail();
		size_t bytes = 0;
		for (int calls = 0; calls < 32 && bytes < kFrameBytes && io.timeMs() - begin < 2; ++calls)
		{
			if (ack)
			{
				int result = io.acknowledge();
				if (result < 0) return fail();
				if (!result) return Result::Pending;
				reset(); return Result::Complete;
			}
			const char* data; size_t available;
			bool prefix = headerSent < headerSize;
			if (prefix) { data = header + headerSent; available = headerSize - headerSent; }
			else
			{
				if (chunkSent == chunkSize)
				{
					if (!remaining)
					{
						if (!io.finishWrite()) return fail();
						ack = true; progressed = io.timeMs();
						continue;
					}
					chunkSize = fread(chunk, 1, std::min(remaining, sizeof(chunk)), file);
					if (!chunkSize) return fail();
					remaining -= chunkSize; chunkSent = 0;
				}
				data = chunk + chunkSent; available = chunkSize - chunkSent;
			}
			available = std::min(available, kFrameBytes - bytes);
			int written = io.write(data, available);
			if (written < 0 || (size_t)written > available) return fail();
			if (!written) return Result::Pending;
			if (prefix) headerSent += written; else chunkSent += written;
			bytes += written; progressed = io.timeMs();
		}
		return Result::Pending;
	}
private:
	Result fail() { reset(); return Result::Failed; }
	FILE* file = nullptr;
	char header[96], chunk[kFrameBytes];
	size_t headerSize = 0, headerSent = 0, remaining = 0, chunkSize = 0, chunkSent = 0;
	uint64_t started = 0, progressed = 0;
	bool ack = false;
};
