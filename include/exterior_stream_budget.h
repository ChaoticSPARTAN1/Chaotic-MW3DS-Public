#pragma once
#include <cstddef>
#include <cstdint>

// Temporary input and imported geometry can coexist in linear memory. Retain
// room for both plus textures/actors rather than requiring a fixed 12 MB.
inline bool cellReadPrefersLinear(size_t heapUsed, size_t linearFree, size_t decodedBytes)
{
    return heapUsed > 76 * 1024 * 1024 && decodedBytes > 0
        && uint64_t(linearFree) >= uint64_t(decodedBytes) * 2 + 2 * 1024 * 1024;
}

// Bound geometry by the decoded files rather than requiring 12 MB for every
// neighbour. Collision and decoded input coexist on the heap during a read.
// Texture imports and actor libraries retain a margin beyond these estimates;
// the linear allocator independently protects its final 512 KB.
inline bool exteriorStreamFits(size_t heapUsed, size_t heapTotal, size_t linearFree,
    size_t cellBytes, size_t actorBytes)
{
    const uint64_t linearNeed = uint64_t(cellBytes) + actorBytes + 2 * 1024 * 1024;
    const uint64_t heapNeed = uint64_t(cellBytes) * 3 + actorBytes + 4 * 1024 * 1024;
    return linearFree >= linearNeed && uint64_t(heapUsed) + heapNeed <= heapTotal;
}
