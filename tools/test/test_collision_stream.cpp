#include "collision.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

template<class T> static void put(FILE* f, T v) { if (fwrite(&v, sizeof(v), 1, f) != 1) std::abort(); }
static void indices(FILE* f, const std::vector<u32>& v, u32 width, bool planar)
{
    if (planar)
    {
        std::vector<u32> delta(v.size());
        u32 previous = 0, mask = width == 2 ? 0xFFFFu : 0xFFFFFFFFu;
        for (size_t i = 0; i < v.size(); i++) { delta[i] = (v[i] - previous) & mask; previous = v[i]; }
        for (u32 b = 0; b < width; b++) for (u32 d : delta) put(f, (u8)(d >> (b * 8)));
    }
    else for (u32 x : v) { if (width == 2) put(f, (u16)x); else put(f, x); }
    if (width == 2 && (v.size() & 1)) put(f, (u16)0);
}
static FILE* fixture(u32 version, u32 triangleWidth, u32 gridWidth, u32 vertices, CollisionMesh& expected)
{
    const float offset[3] = {123.0f, -42.0f, 1000.0f}, scale[3] = {0.25f, 0.5f, 2.0f};
    std::vector<s16> quantized(vertices * 3);
    for (u32 i = 0; i < vertices; i++) for (u32 k = 0; k < 3; k++)
        quantized[i * 3 + k] = (s16)((i * 137 + k * 7001) & 0xFFFFu);
    expected.verts.resize(vertices * 3);
    for (u32 i = 0; i < vertices * 3; i++) expected.verts[i] = offset[i % 3] + quantized[i] * scale[i % 3];
    u32 triangles = vertices ? 600 : 0;
    expected.tris.resize(triangles * 3);
    for (u32 i = 0; i < triangles * 3; i++) expected.tris[i] = (i * 7 + 91) % vertices;
    expected.originX = -500.0f; expected.originY = 700.0f; expected.cellSize = 128.0f;
    expected.nx = vertices ? 32 : 0; expected.ny = vertices ? 16 : 0;
    u32 gridCount = vertices ? 84911 : 0; // The actual failed decoder's index count, odd and across many chunks.
    expected.cellTris.resize(gridCount);
    for (u32 i = 0; i < gridCount; i++) expected.cellTris[i] = (i * 31) % triangles;
    u32 cells = expected.nx * expected.ny;
    expected.cellStart.resize(cells + 1);
    for (u32 i = 0; i <= cells; i++) expected.cellStart[i] = cells ? (u32)((uint64_t)i * gridCount / cells) : 0;
    FILE* f = tmpfile(); if (!f) std::abort();
    put(f, vertices);
    if (version >= 6)
    {
        for (float x : offset) put(f, x);
        for (float x : scale) put(f, x);
        if (version == 7)
        {
            std::vector<u16> delta(quantized.size());
            for (u32 k = 0; k < 3; k++)
            {
                u16 previous = 0;
                for (u32 i = 0; i < vertices; i++)
                { u16 value = (u16)quantized[i * 3 + k]; delta[i * 3 + k] = (u16)(value - previous); previous = value; }
            }
            for (u32 b = 0; b < 6; b++) for (u32 i = 0; i < vertices; i++)
                put(f, (u8)(delta[i * 3 + b / 2] >> ((b & 1) * 8)));
        }
        else for (s16 x : quantized) put(f, x);
        if (quantized.size() & 1) put(f, (u16)0);
        put(f, triangles); put(f, triangleWidth | (gridWidth << 8));
        indices(f, expected.tris, triangleWidth, version == 7);
    }
    else
    {
        for (float x : expected.verts) put(f, x);
        put(f, triangles);
        indices(f, expected.tris, 4, false);
    }
    put(f, expected.originX); put(f, expected.originY); put(f, expected.cellSize);
    put(f, expected.nx); put(f, expected.ny);
    indices(f, expected.cellStart, 4, version == 7);
    indices(f, expected.cellTris, version >= 6 ? gridWidth : 4, version == 7);
    rewind(f); return f;
}
static bool same(const CollisionMesh& a, const CollisionMesh& b)
{
    return a.verts == b.verts && a.tris == b.tris && a.cellStart == b.cellStart && a.cellTris == b.cellTris
        && a.nx == b.nx && a.ny == b.ny && a.originX == b.originX && a.originY == b.originY && a.cellSize == b.cellSize;
}
int main()
{
    int cases = 0;
    for (u32 version : {5u, 6u, 7u}) for (u32 tw : {2u, 4u}) for (u32 gw : {2u, 4u})
    {
        if (version == 5 && (tw != 4 || gw != 4)) continue;
        for (u32 count : {0u, 1u, 255u, 256u, 257u, 301u})
        {
            CollisionMesh expected, actual;
            FILE* f = fixture(version, tw, gw, count, expected);
            if (!collisionRead(actual, f, version) || !same(expected, actual))
            { std::printf("FAIL v%u widths %u/%u vertices %u\n", version, tw, gw, count); return 1; }
            fclose(f); cases++;
        }
    }
    // A truncated final payload must be rejected rather than used as collision data.
    CollisionMesh expected, actual;
    FILE* whole = fixture(7, 2, 2, 301, expected); fseek(whole, 0, SEEK_END); long bytes = ftell(whole) - 8; rewind(whole);
    FILE* shortFile = tmpfile(); if (!shortFile) std::abort();
    char buffer[512];
    while (bytes > 0) { size_t n = (size_t)std::min<long>(bytes, sizeof(buffer)); fread(buffer, 1, n, whole); fwrite(buffer, 1, n, shortFile); bytes -= n; }
    rewind(shortFile);
    if (collisionRead(actual, shortFile, 7)) { std::puts("FAIL truncated payload accepted"); return 1; }
    fclose(shortFile); fclose(whole);
    std::printf("PASS: %d complete v5/v6/v7 collision fixtures and truncated-input rejection\n", cases);
}
