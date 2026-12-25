// test_sky_day.c - which skies have a day and a night (src/graphics/skybox_orbit/sky_day.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/skybox_orbit/sky_day.h"
#include "platform/memory.h"

#include <string.h>

/// Reads this program's own memory, but for the first page.
bool wsmod_memory_read(const uint64_t address, void* buffer, const size_t size) {
    if (address < 0x1000) {
        return false;
    }
    memcpy(buffer, (const void*)(uintptr_t)address, size);
    return true;
}

alignas(8) static uint8_t g_file[0x300];
static uint32_t g_times[70];
static float g_colors[70][4];

/// Whether a sky with grey sunlight has a day.
///
/// @param count   How many keys it has.
/// @param hours   Their hours.
/// @param bright  How bright each is.
/// @return The answer.
static bool day(const uint32_t count, const float hours[], const float bright[]) {
    for (uint32_t i = 0; i < count && i < 70; i++) {
        g_times[i] = (uint32_t)(hours[i] * 3600.0f);
        for (int k = 0; k < 3; k++) {
            g_colors[i][k] = bright[i];
        }
    }
    const void* times = g_times;
    const void* colors = g_colors;
    memcpy(g_file + 0x288, &count, sizeof count);
    memcpy(g_file + 0x290, &times, sizeof times);
    memcpy(g_file + 0x298, &colors, sizeof colors);
    return wsmod_sky_has_day(g_file);
}

int main() {
    // Algoroc's: its night from 22 to 2, with a key at 24
    CHECK(day(9, (const float[]){2, 3, 8, 9, 15, 16, 21, 22, 24},
              (const float[]){0.15f, 0.38f, 0.38f, 0.32f, 0.32f, 0.25f, 0.25f, 0.15f, 0.15f}));
    // midnight is the first key's, though that is later; noon the last one's, though that is earlier
    CHECK(!day(3, (const float[]){2, 12, 22}, (const float[]){0.3f, 0.29f, 0.1f}));
    CHECK(day(3, (const float[]){2, 12, 22}, (const float[]){0.3f, 0.21f, 0.3f}));
    CHECK(!day(2, (const float[]){0, 4}, (const float[]){0.2f, 0.21f}));
    CHECK(day(2, (const float[]){0, 4}, (const float[]){0.2f, 0.3f}));
    // and between two keys it is in between: half way from 0.2 to 0.3
    CHECK(day(3, (const float[]){0, 6, 18}, (const float[]){0.2f, 0.2f, 0.3f}));
    CHECK(!day(3, (const float[]){0, 6, 18}, (const float[]){0.25f, 0.2f, 0.3f}));
    // one mood: one colour, the same twice, or hardly changing
    CHECK(!day(1, (const float[]){0}, (const float[]){0.5f}) && !day(0, nullptr, nullptr));
    CHECK(!day(2, (const float[]){6, 18}, (const float[]){0.5f, 0.5f}));
    CHECK(!day(2, (const float[]){0, 12}, (const float[]){0.5f, 0.54f}));
    CHECK(!day(2, (const float[]){0, 12}, (const float[]){0.0f, 0.0f}));
    CHECK(day(2, (const float[]){0, 12}, (const float[]){0.0f, 0.2f}));
    // a night brighter than the day (Murkmire's), and one as bright, but blue (Whitevale's)
    CHECK(day(2, (const float[]){0, 12}, (const float[]){0.5f, 0.2f}));
    CHECK(!day(2, (const float[]){0, 12}, (const float[]){0.13f, 0.13f}));
    g_colors[0][2] = 0.2f;
    CHECK(wsmod_sky_has_day(g_file));
    // not loaded, or not what is known
    CHECK(!wsmod_sky_has_day(nullptr));
    const uint32_t many = 65;
    memcpy(g_file + 0x288, &many, sizeof many);
    CHECK(!wsmod_sky_has_day(g_file));
    return check_report();
}
