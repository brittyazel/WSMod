// blob_shadow - recognises the game's blob shadow texture by its pixels (see blob_shadow.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "blob_shadow.h"

/// FNV-1a over `rows` rows of `row_bytes` bytes, `pitch` bytes apart.
uint32_t wsmod_blob_shadow_hash(const void* data, const size_t row_bytes, const size_t rows, const size_t pitch) {
    uint32_t hash = 0x811c9dc5u;
    const unsigned char* row = data;
    for (size_t y = 0; y < rows; y++, row += pitch) {
        for (size_t x = 0; x < row_bytes; x++) {
            hash = (hash ^ row[x]) * 0x01000193u;
        }
    }
    return hash;
}

/// The blob shadow's size, and its full-size level's hash.
bool wsmod_blob_shadow_is(const unsigned width, const unsigned height, const void* data, const size_t pitch) {
    constexpr size_t row_bytes = (size_t)WSMOD_BLOB_SHADOW_SIZE * 4;
    if (width != WSMOD_BLOB_SHADOW_SIZE || height != WSMOD_BLOB_SHADOW_SIZE || !data || pitch < row_bytes) {
        return false;
    }
    return wsmod_blob_shadow_hash(data, row_bytes, WSMOD_BLOB_SHADOW_SIZE, pitch) == WSMOD_BLOB_SHADOW_HASH;
}
