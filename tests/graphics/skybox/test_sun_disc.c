// test_sun_disc.c - where a sun's disc is by its bone (src/graphics/skybox/sun_disc.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/skybox/sun_disc.h"
#include "platform/game/sky_things.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// a model, its data, that's numbers and places, and its bones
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

/// Poses the model: its first bone is the model itself, and the disc is ahead of the third.
///
/// @param turned  How far the model and the camera that it is posed for are turned against each other, in radians.
/// @param size    How large the model is.
static void pose(const float turned, const float size) {
    const float c = cosf(turned) * size;
    const float s = sinf(turned) * size;
    const float first[3][4] = {{c, 0.0f, -s}, {0.0f, size, 0.0f}, {s, 0.0f, c}};
    static const float back[3] = {-0.48f, -0.6f, -0.64f}; // in the model's own axes
    memset(g_bones, 0, sizeof g_bones);
    memcpy(g_bones[0], first, sizeof first);
    for (int axis = 0; axis < 3; axis++) {
        for (int k = 0; k < 3; k++) {
            g_bones[2][2][axis] += back[k] * first[k][axis];
        }
    }
}

int main() {
    uint32_t numbers = 10;
    const uint32_t places = 4;
    const uint64_t model = (uint64_t)(uintptr_t)g_model;
    point(g_model + 0x40, g_data);
    point(g_model + 0x338, g_bones);
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    memcpy(g_data + 0x260, &places, sizeof places);
    point(g_data + 0x278, g_numbers);
    point(g_data + 0x268, g_places);
    g_numbers[9] = 3; // the disc's place is the fourth, on the third bone
    g_places[3][1] = 2;

    // the same place on the model however it is turned and seen, and however long ago that was: it is not asked how the
    // model stands now
    float own[3];
    for (int i = 0; i < 8; i++) {
        pose((float)i * 0.8f, i % 2 == 0 ? 1.0f : 1.7f);
        CHECK(wsmod_sun_disc(model, own));
        CHECK(near(own[0], 0.48f, 1e-5f) && near(own[1], 0.6f, 1e-5f) && near(own[2], 0.64f, 1e-5f));
    }
    g_places[3][1] = 0; // a model whose disc is on its first bone: straight ahead
    CHECK(wsmod_sun_disc(model, own) && near(own[2], -1.0f, 1e-5f) && near(own[0], 0.0f, 1e-5f));
    g_places[3][1] = 2;

    numbers = 9; // a model without that number
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    CHECK(!wsmod_sun_disc(model, own));
    numbers = 10;
    memcpy(g_data + 0x270, &numbers, sizeof numbers);
    memset(g_bones[0], 0, sizeof g_bones[0]); // the first bone is not placed yet
    CHECK(!wsmod_sun_disc(model, own));
    memset(g_bones, 0, sizeof g_bones); // none is
    CHECK(!wsmod_sun_disc(model, own));
    point(g_model + 0x40, nullptr); // half loaded
    CHECK(!wsmod_sun_disc(model, own));
    return check_report();
}
