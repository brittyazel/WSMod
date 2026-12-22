// test_shadow_reach.c - host unit tests of `shadow_reach`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/shadow_reach.h"

#include <math.h>

/// A view that is a box: x and z from -10 to 10, y from -5 to 20.
static const float VIEW[6][4] = {
        {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
    };
/// The game's light: down, towards +x and +z.
static const float FROM_SUN[3] = {0.5f, -0.70710677f, 0.5f};

/// Whether a 1 x 2 x 1 m box standing at x, y, 0 passes through the view when moved along the light.
///
/// @param x       Its middle.
/// @param y       Its bottom.
/// @param length  How far it moves.
/// @return What wsmod_shadow_reach_in_view says.
static bool reaches(const float x, const float y, const float length) {
    const float min[3] = {x - 0.5f, y, -0.5f};
    const float max[3] = {x + 0.5f, y + 2.0f, 0.5f};
    return wsmod_shadow_reach_in_view(VIEW, min, max, FROM_SUN, length);
}

/// A box alone, a shadow that comes in after a distance, one that falls away from the view, from above and below.
static void test_reach() {
    CHECK(reaches(0, 0, 0));
    CHECK(!reaches(-12, 0, 0) && !reaches(-12, 0, 1) && reaches(-12, 0, 7) && reaches(-12, 0, INFINITY));
    CHECK(!reaches(12, 0, 0) && !reaches(12, 0, INFINITY));
    CHECK(!reaches(0, 30, 5) && reaches(0, 30, INFINITY));
    CHECK(!reaches(0, -9, INFINITY));
}

/// Whether a box from `x` to `x + width`, 2 m high, or its shadow may show.
///
/// @param x      Its smallest x.
/// @param width  How wide it is.
/// @return What wsmod_shadow_reach_may_show says.
static bool may_show(const float x, const float width) {
    const float min[3] = {x, 0.0f, -0.5f};
    const float max[3] = {x + width, 2.0f, 0.5f};
    return wsmod_shadow_reach_may_show(VIEW, min, max, FROM_SUN);
}

/// In view, out of it with the shadow falling in or away, within the metre's margin or past it; and what is not a box.
static void test_may_show() {
    CHECK(may_show(0, 1) && may_show(-20, 1) && !may_show(20, 1));
    CHECK(may_show(10.9f, 1) && !may_show(11.1f, 1));
    CHECK(may_show(20, 0) && may_show(20, -1) && may_show(20, NAN) && may_show(NAN, 1) && may_show(20, INFINITY));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_reach();
    test_may_show();
    return check_report();
}
