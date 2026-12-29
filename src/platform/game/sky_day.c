// sky_day.c - see sky_day.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_day.h"

#include "../memory.h"

#include <math.h>

/// The file's list of the sunlight's colors: how many, where their times are (seconds since midnight, rising) and
/// where they are (red, green, blue, and one more).
static constexpr uint64_t FILE_SUNLIGHT = 0x288;
static constexpr uint32_t MOST_KEYS = 64; ///< The game's have up to about 20.
static constexpr uint32_t NOON = 12 * 3600;
static constexpr size_t COLORS = 3;
/// By how much a color has to change to count, as a share of the light's brightest. Skies of one mood change by
/// nothing at all, and of those with a day none in use by less than 0.15.
static constexpr float CHANGE = 0.1f;

/// A list's color at a time, as the game takes it (FUN_1407d8350): between two keys in between, before the first and
/// from the last on that one's.
///
/// @param times   The keys' times.
/// @param colors  Their colors.
/// @param count   How many, 2 or more.
/// @param time    The time, in seconds since midnight.
/// @param color   Receives it.
static void color_at(const uint32_t times[], const float colors[][4], const uint32_t count, const uint32_t time,
                     float color[COLORS]) {
    uint32_t after = 0;
    while (after < count && times[after] <= time) {
        after++;
    }
    const uint32_t from = after == 0 ? 0 : after - 1;
    const uint32_t to = after == count ? from : after;
    const float share = to > from ? (float)(time - times[from]) / (float)(times[to] - times[from]) : 0.0f;
    for (size_t i = 0; i < COLORS; i++) {
        color[i] = colors[from][i] + (colors[to][i] - colors[from][i]) * share;
    }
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
    if (!wsmod_memory_read((uint64_t)(uintptr_t)file + FILE_SUNLIGHT, &list, sizeof list)) {
        return false;
    }
    if (list.count < 2 || list.count > MOST_KEYS) {
        return false;
    }
    if (!wsmod_memory_read(list.times, times, list.count * sizeof times[0]) ||
        !wsmod_memory_read(list.colors, colors, list.count * sizeof colors[0])) {
        return false;
    }
    float noon[COLORS];
    float midnight[COLORS];
    color_at(times, colors, list.count, NOON, noon);
    color_at(times, colors, list.count, 0, midnight);
    float brightest = 0.0f;
    float change = 0.0f;
    for (size_t i = 0; i < COLORS; i++) {
        brightest = fmaxf(brightest, fmaxf(noon[i], midnight[i]));
        change = fmaxf(change, fabsf(noon[i] - midnight[i]));
    }
    return change > brightest * CHANGE;
}
