// test_shadow_reach.c - host unit tests of `shadow_reach`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/shadow_reach.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// A view that is a box: x and z from -10 to 10, y from -5 to 20.
static const float VIEW[6][4] = {
        {1, 0, 0, -10}, {-1, 0, 0, -10}, {0, 1, 0, -20}, {0, -1, 0, -5}, {0, 0, 1, -10}, {0, 0, -1, -10},
    };
/// The game's light: down, toward +x and +z.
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

/// In view, out of it with the shadow falling in or away, within the meter's margin or past it; and what is not a box.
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
    CHECK(near_enough(68, 0, 0, 60) && !near_enough(69, 0, 0, 60)); // the light goes on toward +x
    CHECK(!near_enough(200, 0, 0, 60) && near_enough(200, 0, 0, 0));
    CHECK(near_enough(-100, 141.4f, -100, 60)); // 200 m up the light from the camera
    CHECK(!near_enough(100, 141.4f, 100, 60)); // as high, on the other side
    CHECK(!near_enough(-100, 141.4f, 0, 60)); // comes down past the camera, 87 m from it
}

/// Whether the shadow of a 2 m cube may show, with shadows on the ground to 60 m and in the air to 140 m, there from 8 m
/// up, to a camera at (0, 0, 0) that sees everything.
///
/// @param x  Its middle.
/// @param y  Its middle.
/// @param z  Its middle.
/// @return What wsmod_shadow_reach_may_show says.
static bool shows_with_air(const float x, const float y, const float z) {
    WSModShadowCamera camera = {.distance_m = 60.0f, .air_distance_m = 140.0f, .air_above = 8.0f};
    for (int i = 0; i < 6; i++) {
        camera.planes[i][3] = -1.0f; // everything is inside
    }
    memcpy(camera.from_sun, FROM_SUN, sizeof camera.from_sun);
    const float min[3] = {x - 1.0f, y - 1.0f, z - 1.0f};
    const float max[3] = {x + 1.0f, y + 1.0f, z + 1.0f};
    return wsmod_shadow_reach_may_show(&camera, min, max);
}

/// Past the shadows on the ground a low thing is not needed and a high one is, up to the distance of those in the air;
/// one that is far off up the light only if its shadow comes near enough while it is still high.
static void test_air() {
    CHECK(shows_with_air(50, 0, 0) && !shows_with_air(100, 0, 0) && !shows_with_air(100, 5.9f, 0));
    CHECK(shows_with_air(100, 6.1f, 0) && shows_with_air(100, 40, 0) && !shows_with_air(160, 20, 0));
    CHECK(shows_with_air(-100, 60, 0) && !shows_with_air(-180, 20, 0)); // falls 12 m further on, then it is low
    CHECK(near_enough(100, 0, 0, 0)); // no limit stays none
}

/// A number from a row that is the same at each run.
///
/// @param low   The least.
/// @param high  The most.
/// @return It.
static float any(const float low, const float high) {
    static uint32_t state = 12345;
    state = state * 1664525u + 1013904223u;
    return low + (high - low) * (float)(state >> 8) / 16777216.0f;
}

/// Nothing that shows is ever left out: for many boxes, wherever a point of the box's shadow is in view and near
/// enough, on the ground's terms or the air's, the box is kept. And enough are left out for this to mean something.
static void test_nothing_lost() {
    int kept = 0;
    int left_out = 0;
    for (int i = 0; i < 20000; i++) {
        WSModShadowCamera camera = {.distance_m = 60.0f, .air_distance_m = 140.0f, .air_above = any(-10, 30)};
        memcpy(camera.from_sun, FROM_SUN, sizeof camera.from_sun);
        for (int side = 0; side < 6; side++) {
            // a view of 160 m each way, part of it cut off
            camera.planes[side][side / 2] = side % 2 == 0 ? 1.0f : -1.0f;
            camera.planes[side][3] = -any(0, 160);
        }
        float min[3];
        float max[3];
        for (int axis = 0; axis < 3; axis++) {
            min[axis] = axis == 1 ? any(-20, 60) : any(-250, 250);
            max[axis] = min[axis] + any(0.5f, 20);
        }
        const bool keeps = wsmod_shadow_reach_may_show(&camera, min, max);
        kept += keeps;
        if (!keeps) {
            left_out++;
        }
        for (int at = 0; at < 60 && !keeps; at++) {
            const float along = any(0, 300);
            float squared = 0;
            float point[3];
            bool in_view = true;
            for (int axis = 0; axis < 3; axis++) {
                point[axis] = any(min[axis], max[axis]) + along * FROM_SUN[axis];
                squared += point[axis] * point[axis];
                in_view = in_view && point[axis] <= -camera.planes[2 * axis][3] &&
                    -point[axis] <= -camera.planes[2 * axis + 1][3];
            }
            const bool on_the_ground = squared < 60.0f * 60.0f;
            const bool in_the_air = squared < 140.0f * 140.0f && point[1] > camera.air_above;
            CHECK(!(in_view && (on_the_ground || in_the_air)));
        }
    }
    CHECK(kept > 1000 && left_out > 1000);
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
        for (int axis = 0; axis < 3; axis++) {
            // 60 m up and down the light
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
    test_air();
    test_nothing_lost();
    test_narrow();
    return check_report();
}
