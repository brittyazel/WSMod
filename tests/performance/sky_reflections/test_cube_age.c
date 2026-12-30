// test_cube_age.c - host unit tests of `sky_reflections`'s `cube_age`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/sky_reflections/cube_age.h"

/// Two skies, and two cube maps.
static constexpr uint64_t SKY = 0x1000;
static constexpr uint64_t OTHER_SKY = 0x2000;
static constexpr uint64_t CUBE = 0x3000;
static constexpr uint64_t OTHER_CUBE = 0x4000;
static constexpr uint64_t START_MS = 5000;

/// The first is drawn, then none until it is too old, and so on.
static void test_age() {
    WSModCubeAge age = {};
    CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS));
    CHECK(!wsmod_cube_age_due(&age, SKY, CUBE, START_MS));
    CHECK(!wsmod_cube_age_due(&age, SKY, CUBE, START_MS + WSMOD_CUBE_MOST_AGE_MS - 1));
    CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS + WSMOD_CUBE_MOST_AGE_MS));
    // the age counts from the last drawing, not from the last question or the first drawing
    CHECK(!wsmod_cube_age_due(&age, SKY, CUBE, START_MS + 2 * WSMOD_CUBE_MOST_AGE_MS - 1));
    CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS + 2 * WSMOD_CUBE_MOST_AGE_MS));
}

/// Ten a second at any frame rate above that, and every frame below.
static void test_rates() {
    WSModCubeAge age = {};
    uint32_t drawn = 0;
    for (uint64_t ms = 0; ms < 10000; ms += 5) {
        drawn += wsmod_cube_age_due(&age, SKY, CUBE, START_MS + ms) ? 1 : 0;
    }
    CHECK(drawn == 100);
    for (uint64_t ms = 20000; ms < 30000; ms += 200) {
        CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS + ms));
    }
}

/// Another sky or another cube map is drawn at once: what is in it is not known.
static void test_others() {
    WSModCubeAge age = {};
    CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS));
    CHECK(wsmod_cube_age_due(&age, SKY, OTHER_CUBE, START_MS + 1));
    CHECK(!wsmod_cube_age_due(&age, SKY, OTHER_CUBE, START_MS + 2));
    CHECK(wsmod_cube_age_due(&age, OTHER_SKY, CUBE, START_MS + 3));
    CHECK(wsmod_cube_age_due(&age, SKY, CUBE, START_MS + 4));
    CHECK(wsmod_cube_age_due(&age, OTHER_SKY, CUBE, START_MS + 5));
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_age();
    test_rates();
    test_others();
    return check_report();
}
