// test_handover.c - the light's handover from sun to moon (src/features/sun_direction/handover.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/features/sun_direction/handover.h"

#include <math.h>
#include <string.h>

static constexpr float FRAME = 0.01f;

/// A direction in the plane of x and y.
///
/// @param degrees  How high.
/// @param to       Receives it.
static void high(const float degrees, float to[3]) {
    to[0] = cosf(degrees * 3.14159265f / 180.0f);
    to[1] = sinf(degrees * 3.14159265f / 180.0f);
    to[2] = 0.0f;
}

/// A sun that moves on is followed in full light.
static void test_follows() {
    WSModHandover handover = {};
    float sun[3];
    for (int i = 0; i < 1000; i++) {
        high(25.0f + 0.1f * (float)i, sun);
        CHECK(wsmod_handover_step(&handover, sun, FRAME) == 1.0f);
        CHECK(memcmp(handover.to_light, sun, sizeof sun) == 0);
    }
}

/// A leap: the old direction until the light is out, never a jump of the light, and all of it back in the end.
static void test_leaps() {
    WSModHandover handover = {};
    float sun[3];
    float moon[3];
    high(25.0f, sun);
    high(120.0f, moon);
    float last = wsmod_handover_step(&handover, sun, FRAME);
    bool turned = false;
    float seconds = 0.0f;
    while (seconds < 2.0f * WSMOD_HANDOVER_SECONDS + 0.1f) {
        const float light = wsmod_handover_step(&handover, moon, FRAME);
        seconds += FRAME;
        CHECK(fabsf(light - last) < 0.01f);
        const bool turns = !turned && memcmp(handover.to_light, moon, sizeof moon) == 0;
        if (turns) {
            CHECK(light == 0.0f && fabsf(seconds - WSMOD_HANDOVER_SECONDS) < 0.1f);
            turned = true;
        }
        CHECK(turned || memcmp(handover.to_light, sun, sizeof sun) == 0);
        last = light;
    }
    CHECK(turned && last == 1.0f);
}

/// A leap taken back before the light is out: it comes up again where it was.
static void test_taken_back() {
    WSModHandover handover = {};
    float sun[3];
    float moon[3];
    high(25.0f, sun);
    high(120.0f, moon);
    CHECK(wsmod_handover_step(&handover, sun, FRAME) == 1.0f);
    const float half = wsmod_handover_step(&handover, moon, WSMOD_HANDOVER_SECONDS / 2.0f);
    CHECK(fabsf(half - 0.5f) < 0.001f);
    CHECK(wsmod_handover_step(&handover, sun, WSMOD_HANDOVER_SECONDS) == 1.0f);
    CHECK(memcmp(handover.to_light, sun, sizeof sun) == 0);
}

int main() {
    test_follows();
    test_leaps();
    test_taken_back();
    return check_report();
}
