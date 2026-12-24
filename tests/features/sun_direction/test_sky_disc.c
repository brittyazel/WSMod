// test_sky_disc.c - which of a sky's discs shines, and where (src/features/sun_direction/sky_disc.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/features/sun_direction/sky_disc.h"
#include "../../../src/platform/memory.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// Reads this program's own memory, but for the first page.
bool wsmod_memory_read(const uint64_t address, void* buffer, const size_t size) {
    if (address < 0x1000) {
        return false;
    }
    memcpy(buffer, (const void*)(uintptr_t)address, size);
    return true;
}

// a scene, its sky, the sky shown, its file, its two models (a sun and a moon) and the moon's name
alignas(8) static uint8_t g_scene[0x600];
alignas(8) static uint8_t g_sky[0x600];
alignas(8) static uint8_t g_shown[0x200];
alignas(8) static uint8_t g_file[0x20];
alignas(8) static uint8_t g_places[2][0x20];
alignas(8) static uint8_t g_models[2][0x400];
alignas(8) static uint8_t g_resource[0x20];
static const uint16_t MOON_NAME[] = {'A', '_', 'M', 'o', 'o', 'n', '.', 'm', '3', 0};

/// Writes a pointer.
///
/// @param at  Where.
/// @param to  To what.
static void point(uint8_t* at, const void* to) {
    memcpy(at, &to, sizeof to);
}

/// Puts a model in the sky.
///
/// @param index    0 for the sun, 1 for the moon.
/// @param height   In degrees.
/// @param red      Its colour's red; the rest is black.
static void put(const int index, const float height, const float red) {
    const float values[6] = {height, 0.0f, red, 0.0f, 0.0f, 1.0f};
    point(g_places[index], g_models[index]);
    memcpy(g_places[index] + 8, values, sizeof values);
}

/// Whether a disc is found at a height.
///
/// @param light   Which it is to be.
/// @param height  In degrees.
/// @return True if so.
static bool found(const WSModSkyLight light, const float height) {
    float to_disc[3];
    return wsmod_sky_disc(g_scene, 30.0f, 14.0f, to_disc) == light &&
        fabsf(to_disc[1] - sinf(height * 3.14159265f / 180.0f)) < 1e-4f;
}

int main() {
    const float whole = 1.0f;
    const uint64_t count = 2;
    const uint32_t file[2] = {1, 0}; // it has a sun: the first model
    point(g_scene + 0x120, g_sky);
    point(g_sky + 0x530, g_shown);
    point(g_shown + 0x8, g_file);
    memcpy(g_shown + 0x100, &whole, sizeof whole);
    point(g_shown + 0x118, g_places);
    memcpy(g_shown + 0x120, &count, sizeof count);
    memcpy(g_file + 0x8, file, sizeof file);
    point(g_models[1] + 0x38, g_resource);
    point(g_resource + 0x18, MOON_NAME);

    float to_disc[3];
    put(0, 40.0f, 0.5f);
    put(1, 60.0f, 0.6f);
    CHECK(found(WSMOD_SKY_SUN, 40.0f)); // by day, though the moon is up too, and higher
    put(0, 29.0f, 0.5f);
    put(1, 9.0f, 0.6f);
    CHECK(found(WSMOD_SKY_SUN, 29.0f)); // a morning: the sun is low, the moon lower
    // an evening in Algoroc: the sun is low, the moon still shows, then sinks behind the hills
    put(0, 29.0f, 0.5f);
    put(1, 51.0f, 0.6f);
    CHECK(found(WSMOD_SKY_MOON, 51.0f));
    put(0, 9.5f, 0.1f);
    put(1, 10.5f, 0.6f);
    CHECK(wsmod_sky_disc(g_scene, 30.0f, 14.0f, to_disc) == WSMOD_SKY_NEITHER); // and not the sun again
    put(0, 20.0f, 0.0f);
    put(1, 9.0f, 0.6f);
    // the night: the sun stands there still, but black
    CHECK(wsmod_sky_disc(g_scene, 30.0f, 14.0f, to_disc) == WSMOD_SKY_NEITHER);
    put(1, 40.0f, 0.6f);
    CHECK(found(WSMOD_SKY_MOON, 40.0f)); // a moon that is up at night
    put(1, 40.0f, 0.0f);
    CHECK(wsmod_sky_disc(g_scene, 30.0f, 14.0f, to_disc) == WSMOD_SKY_NEITHER); // black as well
    put(0, 5.0f, 0.5f);
    CHECK(found(WSMOD_SKY_SUN, 5.0f)); // a low sun with no moon to take over
    point(g_scene + 0x120, nullptr);
    CHECK(wsmod_sky_disc(g_scene, 30.0f, 14.0f, to_disc) == WSMOD_SKY_UNKNOWN);
    return check_report();
}
