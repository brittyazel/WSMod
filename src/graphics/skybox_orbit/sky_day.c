// sky_day.c - see sky_day.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_day.h"

#include "../../platform/memory.h"

/// The file's list of the sunlight's colours: how many, where their times are (seconds since midnight, rising) and
/// where they are (red, green, blue and one more).
static constexpr uint64_t FILE_SUNLIGHT = 0x288;
static constexpr uint32_t MOST_KEYS = 64; ///< The game's have up to about 20.
static constexpr uint32_t DAY = 24 * 3600;
static constexpr float BRIGHTER = 1.25f;
/// How bright a colour is to the eye.
static constexpr float RED = 0.2125f;
static constexpr float GREEN = 0.7154f;
static constexpr float BLUE = 0.0721f;

/// How bright a list's colour is at a time: between two keys in between, and from the last on towards the first.
///
/// @param times   The keys' times.
/// @param colors  Their colours.
/// @param count   How many, 2 or more.
/// @param time    The time, in seconds since midnight.
/// @return It.
static float brightness_at(const uint32_t times[], const float colors[][4], const uint32_t count, const uint32_t time) {
    uint32_t after = 0;
    while (after < count && times[after] <= time) {
        after++;
    }
    const uint32_t from = after == 0 ? count - 1 : after - 1;
    const uint32_t to = after == count ? 0 : after;
    const uint32_t start = after == 0 ? times[from] - DAY : times[from]; // yesterday's: below 0, which cancels out
    const uint32_t end = after == count ? times[to] + DAY : times[to];
    const uint32_t length = end - start;
    const float share = length > 0 ? (float)(time - start) / (float)length : 0.0f;
    const float* a = colors[from];
    const float* b = colors[to];
    const float before = RED * a[0] + GREEN * a[1] + BLUE * a[2];
    const float next = RED * b[0] + GREEN * b[1] + BLUE * b[2];
    return before + (next - before) * share;
}

/// Noon against midnight.
bool wsmod_sky_has_day(const uint8_t* file) {
    struct {
        uint32_t count;
        uint32_t unused;
        uint64_t times;
        uint64_t colors;
    } list;
    uint32_t times[MOST_KEYS];
    float colors[MOST_KEYS][4];
    if (!wsmod_memory_read((uint64_t)(uintptr_t)file + FILE_SUNLIGHT, &list, sizeof list) || list.count < 2 ||
        list.count > MOST_KEYS || !wsmod_memory_read(list.times, times, list.count * sizeof times[0]) ||
        !wsmod_memory_read(list.colors, colors, list.count * sizeof colors[0])) {
        return false;
    }
    const float noon = brightness_at(times, colors, list.count, DAY / 2);
    const float midnight = brightness_at(times, colors, list.count, 0);
    return noon > 0.0f && noon >= midnight * BRIGHTER;
}
