// test_shadow_reach.c - host unit tests of `shadow_reach`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/shadow_reach.h"

#include <math.h>
#include <string.h>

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

/// Whether the shadow of a box from `x` to `x + width`, 2 m high, may show.
///
/// @param x         Its smallest x.
/// @param width     How wide it is.
/// @param distance  How far from the camera, at (0, 0, 0), shadows show; 0: not known.
/// @return What wsmod_shadow_reach_may_show says.
static bool may_show(const float x, const float width, const float distance) {
    WSModShadowCamera camera = {.distance_m = distance};
    memcpy(camera.planes, VIEW, sizeof camera.planes);
    memcpy(camera.from_sun, FROM_SUN, sizeof camera.from_sun);
    const float min[3] = {x, 0.0f, -0.5f};
    const float max[3] = {x + width, 2.0f, 0.5f};
    return wsmod_shadow_reach_may_show(&camera, min, max);
}

/// In view, out of it with the shadow falling in or away, within the metre's margin or past it; and what is not a box.
static void test_view() {
    CHECK(may_show(0, 1, 0) && may_show(-20, 1, 0) && !may_show(20, 1, 0));
    CHECK(may_show(10.9f, 1, 0) && !may_show(11.1f, 1, 0));
    CHECK(may_show(20, 0, 0) && may_show(20, -1, 0) && may_show(20, NAN, 0) && may_show(NAN, 1, 0) &&
        may_show(20, INFINITY, 0));
}

/// Whether the shadow of a 2 m cube may show to a camera at (0, 0, 0) that sees everything.
///
/// @param x         Its middle.
/// @param y         Its middle.
/// @param z         Its middle.
/// @param distance  How far shadows show.
/// @return What wsmod_shadow_reach_may_show says.
static bool near_enough(const float x, const float y, const float z, const float distance) {
    WSModShadowCamera camera = {.distance_m = distance};
    for (int i = 0; i < 6; i++) {
        camera.planes[i][3] = -1.0f; // everything is inside
    }
    memcpy(camera.from_sun, FROM_SUN, sizeof camera.from_sun);
    const float min[3] = {x - 1.0f, y - 1.0f, z - 1.0f};
    const float max[3] = {x + 1.0f, y + 1.0f, z + 1.0f};
    return wsmod_shadow_reach_may_show(&camera, min, max);
}

/// With shadows showing to 60 m (5 m more are allowed, and the box's own 3.5 m with its margin): what stands within
/// that; past it with the light going away; far off up the light, its shadow coming down to the camera; as far off to
/// the side of it; and with no distance known, everything.
static void test_distance() {
    CHECK(near_enough(0, 0, 0, 60) && near_enough(60, 0, 0, 60));
    CHECK(near_enough(68, 0, 0, 60) && !near_enough(69, 0, 0, 60)); // the light goes on towards +x
    CHECK(!near_enough(200, 0, 0, 60) && near_enough(200, 0, 0, 0));
    CHECK(near_enough(-100, 141.4f, -100, 60)); // 200 m up the light from the camera
    CHECK(!near_enough(100, 141.4f, 100, 60)); // as high, on the other side
    CHECK(!near_enough(-100, 141.4f, 0, 60)); // comes down past the camera, 87 m from it
}

/// A view along the light narrowed around (100, 10, 50): a box up or down the light from there stays in it, one 20 m
/// to any side does not; its ends stay where they were; and a side that was nearer already stays too.
static void test_narrow() {
    constexpr float at[3] = {100.0f, 10.0f, 50.0f};
    // across the light: level, and at a right angle to both (the light's steepness is 45 degrees)
    constexpr float level[3] = {0.70710677f, 0.0f, -0.70710677f};
    constexpr float other[3] = {0.5f, 0.70710677f, 0.5f};
    float planes[6][4];
    for (int axis = 0; axis < 3; axis++) {
        planes[0][axis] = level[axis];
        planes[1][axis] = -level[axis];
        planes[2][axis] = other[axis];
        planes[3][axis] = -other[axis];
        planes[4][axis] = FROM_SUN[axis];
        planes[5][axis] = -FROM_SUN[axis];
    }
    for (int i = 0; i < 6; i++) {
        planes[i][3] = -500.0f;
    }
    planes[1][3] = -5.0f - (planes[1][0] * at[0] + planes[1][1] * at[1] + planes[1][2] * at[2]); // 5 m away already
    const float nearer = planes[1][3];
    wsmod_shadow_reach_narrow(planes, at, FROM_SUN, 13.0f);
    CHECK(planes[1][3] == nearer && planes[4][3] == -500.0f && planes[5][3] == -500.0f);
    for (int side = -1; side <= 1; side += 2) {
        float min[3];
        float max[3];
        for (int axis = 0; axis < 3; axis++) { // 60 m up and down the light
            min[axis] = at[axis] + (float)side * 60.0f * FROM_SUN[axis] - 0.5f;
            max[axis] = min[axis] + 1.0f;
        }
        CHECK(wsmod_shadow_reach_in_view(planes, min, max, FROM_SUN, 0.0f));
        for (int axis = 0; axis < 3; axis++) {
            min[axis] = at[axis] + (float)side * 20.0f * level[axis] - 0.5f;
            max[axis] = min[axis] + 1.0f;
        }
        CHECK(!wsmod_shadow_reach_in_view(planes, min, max, FROM_SUN, 0.0f));
        for (int axis = 0; axis < 3; axis++) {
            min[axis] = at[axis] + (float)side * 20.0f * other[axis] - 0.5f;
            max[axis] = min[axis] + 1.0f;
        }
        CHECK(!wsmod_shadow_reach_in_view(planes, min, max, FROM_SUN, 0.0f));
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_reach();
    test_view();
    test_distance();
    test_narrow();
    return check_report();
}
