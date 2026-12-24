// test_beam_height.c - beams by how high the light stands (src/graphics/sunbeams/beam_height.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/sunbeams/beam_height.h"

#include <math.h>

/// The share at a height.
///
/// @param degrees  The height.
/// @return It.
static float at(const float degrees) {
    return wsmod_beam_height_share(sinf(degrees * 3.14159265f / 180.0f));
}

int main() {
    CHECK(near(wsmod_beam_height_share(0.70710677f), 1.0f, 1e-5f)); // the game's own light: as ever
    CHECK(at(65.0f) == 1.0f && wsmod_beam_height_share(1.1f) == 1.0f);
    CHECK(at(25.0f) == 0.0f && at(26.9f) == 0.0f && at(0.0f) == 0.0f && at(-40.0f) == 0.0f);
    CHECK(near(at(32.5f), 0.5f, 1e-3f) && near(at(38.0f), 1.0f, 1e-4f));
    for (float degrees = 20.0f; degrees < 60.0f; degrees += 0.5f) {
        CHECK(at(degrees + 0.5f) >= at(degrees) && at(degrees + 0.5f) - at(degrees) < 0.08f);
    }
    return check_report();
}
