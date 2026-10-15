#pragma once

#include <cstddef>
#include <cstdio>

// Data files may be zlib-compressed by the converter: 'MWZ1', u32 original size, zlib stream.
// These helpers read either form transparently.

// Probe decoded bytes from the MWZ1 header, or the size of an uncompressed file.
// Returns zero for a missing/unreadable file; this does not validate its payload.
size_t zDecodedBytes(const char* path);

// Whole file (inflated if needed), NUL-terminated; free() it. nullptr if missing or corrupt.
char* zreadAll(const char* path, size_t* size = nullptr);

// Prefer linear memory for a large temporary inflated buffer. Check usedLinear before freeing.
char* zreadAllPreferLinear(const char* path, size_t* size, bool* usedLinear);

// A read-only stream over the file's (inflated) contents; close with zclose.
// preferLinear keeps a large temporary cell buffer off the ordinary heap when
// that heap is crowded; it falls back to ordinary memory if linear allocation fails.
FILE* zopen(const char* path, bool preferLinear = false);
void zclose(FILE* f);
int zOpenCount();                              // debug: zopen streams still open
size_t zLinearBytes();                         // open decoded buffers in linear memory
