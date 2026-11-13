#pragma once
#include <cstdint>

// Independent cosmetic randomness: weather rendering must not advance the
// AI/script/combat random stream (adapted from upstream 8a6a8df).
struct VisualRng
{
    std::uint32_t state=12345u;
    std::uint32_t next() { state=state*1664525u+1013904223u;return state>>8; }
};
