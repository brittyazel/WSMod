// test_beam_height.c - beams by how high the light stands (src/graphics/godrays/beam_height.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/godrays/beam_height.h"

#include <math.h>

/// The share at a height.
///
/// @param degrees  The height.
/// @return It.
static float at(const float degrees) {
    return wsmod_beam_height_share(sinf(degrees * 3.14159265f / 180.0f));
}

/// The player's height: at once at first and in another place, slowly else, the same at any frame rate.
static void test_follow() {
    CHECK(wsmod_beam_height_follow(INFINITY, -1056.0f, 0.02f) == -1056.0f);
    float at_50 = 0.0f; // a climb of 2 m, at 50 and at 200 frames a second
    float at_200 = 0.0f;
    for (int i = 0; i < 75; i++) {
        at_50 = wsmod_beam_height_follow(at_50, 2.0f, 0.02f);
    }
    for (int i = 0; i < 300; i++) {
        at_200 = wsmod_beam_height_follow(at_200, 2.0f, 0.005f);
    }
    CHECK(near(at_50, 2.0f * 0.6321f, 1e-3f) && near(at_50, at_200, 1e-3f)); // after a second and a half
    CHECK(wsmod_beam_height_follow(0.0f, 0.5f, 0.02f) < 0.01f); // a jump
    CHECK(wsmod_beam_height_follow(0.0f, 500.0f, 0.001f) == 480.0f);
    CHECK(wsmod_beam_height_follow(0.0f, -500.0f, 0.001f) == -480.0f);
}

int main() {
    test_follow();
    CHECK(near(wsmod_beam_height_share(0.70710677f), 1.0f, 1e-5f)); // the game's own light: as ever
    CHECK(at(65.0f) == 1.0f && wsmod_beam_height_share(1.1f) == 1.0f);
    CHECK(at(25.0f) == 0.0f && at(26.9f) == 0.0f && at(0.0f) == 0.0f && at(-40.0f) == 0.0f);
    CHECK(near(at(32.5f), 0.5f, 1e-3f) && near(at(38.0f), 1.0f, 1e-4f));
    for (float degrees = 20.0f; degrees < 60.0f; degrees += 0.5f) {
        CHECK(at(degrees + 0.5f) >= at(degrees) && at(degrees + 0.5f) - at(degrees) < 0.08f);
    }
    return check_report();
}
