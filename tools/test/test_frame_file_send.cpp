#include "frame_file_send.h"
#include <cassert>
#include <string>

struct Io : FrameFileIo {
    uint64_t now = 0;
    size_t partial = 2048;
    bool blocked = false, error = false, finished = false;
    int ack = 0;
    std::string received;
    uint64_t timeMs() override { return now; }
    int write(const char* data, size_t size) override {
        if (error) return -1;
        if (blocked) return 0;
        size = std::min(size, partial);
        received.append(data, size);
        return (int)size;
    }
    bool finishWrite() override { assert(!finished); finished = true; return !error; }
    int acknowledge() override { assert(finished); return ack; }
};

FILE* input(const std::string& bytes) {
    FILE* file = tmpfile(); assert(file);
    assert(fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size());
    rewind(file); return file;
}

int main() {
    const std::string body(576054, 'x'), header = "MW3DS1 shot 4 576054\n";
    FrameFileSend send; Io io;
    assert(send.start(input(body), header.c_str(), body.size(), io.now));
    io.blocked = true;
    assert(send.tick(io) == FrameFileSend::Result::Pending && io.received.empty());
    io.blocked = false;
    int frames = 0;
    while (!io.finished) {
        auto previous = io.received.size();
        assert(send.tick(io) == FrameFileSend::Result::Pending);
        assert(io.received.size() - previous <= FrameFileSend::kFrameBytes);
        io.now += 20; assert(++frames < 50);
    }
    assert(frames > 8 && io.received == header + body);
    assert(send.active());
    io.ack = 1;
    assert(send.tick(io) == FrameFileSend::Result::Complete && !send.active());
    // Stalled peers, missing file bytes, network errors, and reset release the file.
    Io stalled; assert(send.start(input(body), header.c_str(), body.size(), 0));
    stalled.now = 5001; assert(send.tick(stalled) == FrameFileSend::Result::Failed);
    Io shortFile; assert(send.start(input("small"), header.c_str(), body.size(), 0));
    assert(send.tick(shortFile) == FrameFileSend::Result::Failed && !send.active());
    Io failed; failed.error = true;
    assert(send.start(input(body), header.c_str(), body.size(), 0));
    assert(send.tick(failed) == FrameFileSend::Result::Failed);
    for (int pass = 0; pass < 100; ++pass) {
        assert(send.start(input(body), header.c_str(), body.size(), 0)); send.reset();
    }
    puts("FRAMEFILESEND PASS: partial writes, backpressure, frame limits, ACK, timeout, errors, retry");
}
