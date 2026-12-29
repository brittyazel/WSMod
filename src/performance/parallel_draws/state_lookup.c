// state_lookup.c - see state_lookup.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "state_lookup.h"

#include "../../platform/game/renderer_layout.h"

#include <stddef.h>
#include <string.h>

/// Where in the renderer the wanted states' descriptions are, by dirty bit (1 rasterizer, 2 depth-stencil, 4 blend).
static constexpr size_t STATE_DESCRIPTION[WSMOD_RENDERER_STATE_MAP_COUNT] = {0x1c0c, 0x1c6c, 0x1ce8};
/// A map's header: entries (+0x00), buckets (+0x08), the bucket array (+0x10), the hash function (+0x18), and the
/// compare function (+0x20); a bucket is a chain of entries: hash (+0x00), next (+0x08), the description (+0x10).
static constexpr size_t MAP_BUCKET_COUNT = 0x08;
static constexpr size_t MAP_BUCKETS = 0x10;
static constexpr size_t MAP_HASH = 0x18;
static constexpr size_t MAP_EQUAL = 0x20;
/// What the flush sets in the depth-stencil description before it hashes it: DepthEnable (+0x1c6c) from the write
/// mask (+0x1c70) and the comparison (+0x1c74), and with StencilEnable (+0x1c78) the back face (+0x1c90, 16 bytes)
/// from the front face (+0x1c80).
static constexpr size_t DEPTH_ENABLE = 0x1c6c;
static constexpr size_t DEPTH_WRITE_MASK = 0x1c70;
static constexpr size_t DEPTH_FUNC = 0x1c74;
static constexpr size_t STENCIL_ENABLE = 0x1c78;
static constexpr size_t STENCIL_FRONT = 0x1c80;
static constexpr size_t STENCIL_BACK = 0x1c90;
static constexpr int32_t COMPARISON_ALWAYS = 8;

/// A state map's hash function: the hash of the description at `description`.
typedef uint64_t StateHash(const void* description);
/// A state map's compare function: nonzero when the descriptions at `description` and `stored` are the same.
typedef int32_t StateEqual(const void* description, const void* stored);

/// Whether the description at `description` is in the state map whose header is at `map`, looked up the way the
/// flush does. Reads the map only.
///
/// @param map          The map's header.
/// @param description  The wanted state's description.
/// @return True if an entry with its hash compares equal to it.
static bool in_state_map(const uint8_t* map, const void* description) {
    uint64_t bucket_count;
    const uint64_t* const* buckets;
    StateHash* hash;
    StateEqual* equal;
    memcpy(&bucket_count, map + MAP_BUCKET_COUNT, sizeof bucket_count);
    memcpy(&buckets, map + MAP_BUCKETS, sizeof buckets);
    memcpy(&hash, map + MAP_HASH, sizeof hash);
    memcpy(&equal, map + MAP_EQUAL, sizeof equal);
    if (bucket_count == 0 || !buckets || !hash || !equal) {
        return false;
    }
    const uint64_t wanted = hash(description);
    for (const uint64_t* entry = buckets[wanted % bucket_count]; entry; entry = (const uint64_t*)entry[1]) {
        if (entry[0] == wanted && equal(description, entry + 2) != 0) {
            return true;
        }
    }
    return false;
}

/// First the depth-stencil description as the flush leaves it, then each dirty state in its map.
bool wsmod_state_lookup_all_known(uint8_t* renderer, const uint8_t* maps, const uint32_t dirty) {
    if ((dirty & 2) != 0) {
        int32_t write_mask;
        int32_t func;
        int32_t stencil;
        memcpy(&write_mask, renderer + DEPTH_WRITE_MASK, sizeof write_mask);
        memcpy(&func, renderer + DEPTH_FUNC, sizeof func);
        memcpy(&stencil, renderer + STENCIL_ENABLE, sizeof stencil);
        const int32_t enable = write_mask == 0 && func == COMPARISON_ALWAYS ? 0 : 1;
        memcpy(renderer + DEPTH_ENABLE, &enable, sizeof enable);
        if (stencil == 1) {
            memcpy(renderer + STENCIL_BACK, renderer + STENCIL_FRONT, 16);
        }
    }
    for (size_t i = 0; i < WSMOD_RENDERER_STATE_MAP_COUNT; i++) {
        if ((dirty & (1u << i)) != 0 &&
            !in_state_map(maps + WSMOD_RENDERER_STATE_MAPS[i], renderer + STATE_DESCRIPTION[i])) {
            return false;
        }
    }
    return true;
}
