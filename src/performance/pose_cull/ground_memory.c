// ground_memory.c - see ground_memory.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_memory.h"

#include <math.h>
#include <string.h>

/// Farther out than this, in metres, there is no world: 21 bits of 2 cm reach 20,971 m each way, 17 of 5 cm 3,276.
static constexpr float MOST_SIDEWAYS_M = 20000.0f;
static constexpr float MOST_UP_M = 3000.0f;

/// Spreads a number's bits (splitmix64): marks of places side by side are nothing alike. No two become the same.
///
/// @param number  The number.
/// @return It.
static uint64_t spread(uint64_t number) {
    number = (number ^ number >> 30) * 0xbf58476d1ce4e5b9u;
    number = (number ^ number >> 27) * 0x94d049bb133111ebu;
    return number ^ number >> 31;
}

/// The three steps from the world's middle, 21 + 21 + 17 bits, spread, with the scene's address mixed in.
uint64_t wsmod_ground_memory_mark(const void* scene, const float at[3]) {
    if (!(fabsf(at[0]) < MOST_SIDEWAYS_M && fabsf(at[1]) < MOST_UP_M && fabsf(at[2]) < MOST_SIDEWAYS_M)) {
        return 0;
    }
    const uint64_t x = (uint64_t)((int64_t)floorf(at[0] / WSMOD_GROUND_MEMORY_SIDE_M) + (1 << 20));
    const uint64_t y = (uint64_t)((int64_t)floorf(at[1] / WSMOD_GROUND_MEMORY_HEIGHT_M) + (1 << 16));
    const uint64_t z = (uint64_t)((int64_t)floorf(at[2] / WSMOD_GROUND_MEMORY_SIDE_M) + (1 << 20));
    const uint64_t place = x << 38 | z << 17 | y;
    return spread(place ^ spread((uint64_t)(uintptr_t)scene));
}

/// Both halves read, and believed only if they give the mark.
bool wsmod_ground_memory_find(WSModGroundMemory* memory, const uint64_t mark, const uint32_t now_ms, float* height) {
    const size_t at = mark % WSMOD_GROUND_MEMORY_ENTRIES;
    const uint64_t answer = atomic_load_explicit(&memory->entries[at].answer, memory_order_relaxed);
    const uint64_t mixed = atomic_load_explicit(&memory->entries[at].mixed, memory_order_relaxed);
    if (mark == 0 || answer == 0 || (mixed ^ answer) != mark) {
        return false;
    }
    const uint32_t age_ms = now_ms - (uint32_t)answer;
    const uint32_t good_ms = WSMOD_GROUND_MEMORY_GOOD_MS + (uint32_t)(mark >> 32) % WSMOD_GROUND_MEMORY_LONGER_MS;
    if (age_ms >= good_ms) {
        return false;
    }
    const uint32_t bits = (uint32_t)(answer >> 32);
    memcpy(height, &bits, sizeof bits);
    return true;
}

/// Over whatever was in its entry.
void wsmod_ground_memory_keep(WSModGroundMemory* memory, const uint64_t mark, const uint32_t now_ms,
                              const float height) {
    if (mark == 0) {
        return;
    }
    uint32_t bits;
    memcpy(&bits, &height, sizeof bits);
    const uint64_t answer = (uint64_t)bits << 32 | now_ms;
    const size_t at = mark % WSMOD_GROUND_MEMORY_ENTRIES;
    atomic_store_explicit(&memory->entries[at].mixed, mark ^ answer, memory_order_relaxed);
    atomic_store_explicit(&memory->entries[at].answer, answer, memory_order_relaxed);
}
