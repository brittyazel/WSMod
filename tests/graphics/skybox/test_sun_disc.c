// test_sun_disc.c - where a sun's disc is by its bone (src/graphics/skybox/sun_disc.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/skybox/sun_disc.h"
#include "platform/game/sky_things.h"
#include "platform/log.h"
#include "platform/memory.h"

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

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

// a scene; a model, its data, that's numbers and places, and its bones
alignas(8) static uint8_t g_scene[0x600];
alignas(8) static uint8_t g_model[0x400];
alignas(8) static uint8_t g_data[0x300];
static uint16_t g_numbers[10];
static uint16_t g_places[4][2];
static float g_bones[3][4][4];

/// Writes a pointer.
///
/// @param at  Where.
/// @param to  To what.
static void point(uint8_t* at, const void* to) {
    memcpy(at, &to, sizeof to);
}

int main() {
    // the camera looks east: its side is to the south, and what is ahead of it is down its third axis
    static const float camera[4][4] = {
            {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f},
        };
    memcpy(g_scene + 0x4c0, camera, sizeof camera);
    uint32_t numbers = 10;
    const uint32_t places = 4;
    point(g_model + 0x40, g_data);
    point(g_model + 0x338, g_bones);
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    memcpy(g_data + 0x260, &places, sizeof places);
    point(g_data + 0x278, g_numbers);
    point(g_data + 0x268, g_places);
    g_numbers[9] = 3; // the disc's place is the fourth, on the third bone
    g_places[3][1] = 2;
    const float back[3] = {0.6f, -1.6f, 1.0f}; // twice as long, as a bone of a larger model is: half of it below
    const float length = sqrtf(back[0] * back[0] + back[1] * back[1] + back[2] * back[2]);
    memcpy(g_bones[2][2], back, sizeof back);

    float to_disc[3];
    CHECK(wsmod_sun_disc(g_scene, (uint64_t)(uintptr_t)g_model, to_disc));
    CHECK(near(to_disc[0], 1.0f / length, 1e-5f) && near(to_disc[1], 1.6f / length, 1e-5f) &&
        near(to_disc[2], -0.6f / length, 1e-5f));
    numbers = 9; // a model without that number
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    CHECK(!wsmod_sun_disc(g_scene, (uint64_t)(uintptr_t)g_model, to_disc));
    numbers = 10;
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    memset(g_bones, 0, sizeof g_bones); // not placed yet
    CHECK(!wsmod_sun_disc(g_scene, (uint64_t)(uintptr_t)g_model, to_disc));
    point(g_model + 0x40, nullptr); // half loaded
    CHECK(!wsmod_sun_disc(g_scene, (uint64_t)(uintptr_t)g_model, to_disc));
    return check_report();
}
