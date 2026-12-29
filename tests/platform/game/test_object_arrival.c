// test_object_arrival.c - host unit tests of game/object_arrival
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/object_arrival.h"

#include <math.h>
#include <string.h>

/// How far things are drawn from, in the tests.
static constexpr float REACH = 600.0f;
static constexpr float ANYWHERE = 1.0e6f;

static WSModViewpoints g_views;
static double g_now_ms;

/// Has the player travel along x, with the camera 10 m behind.
///
/// @param from      Where they are at first, a frame from now.
/// @param speed     In meters a second.
/// @param for_ms    How long.
/// @param frame_ms  How long a frame takes.
/// @return Where they are at last.
static float travel(const float from, const float speed, const double for_ms, const double frame_ms) {
    float x = from;
    const double start_ms = g_now_ms;
    while (g_now_ms - start_ms < for_ms) {
        g_now_ms += frame_ms;
        x = from + speed * (float)((g_now_ms - start_ms) / 1000.0);
        const WSModViewpoint now = {.at_ms = g_now_ms, .middle = {x, 0.0f, 0.0f}, .eye = {x - 10.0f, 5.0f, 0.0f}};
        wsmod_viewpoints_note(&g_views, &now);
    }
    return x;
}

/// Forgets every viewpoint.
static void start_over() {
    memset(&g_views, 0, sizeof g_views);
}

/// How solid a box 20 m wide is.
///
/// @param edge           Where its nearest edge is, along x.
/// @param view_distance  From how far it is drawn by that.
/// @param size_distance  And by its size, from the camera to its center.
/// @return It.
static float solid(const float edge, const float view_distance, const float size_distance) {
    const WSModBody body = {
            .min = {edge, -5.0f, -10.0f}, .max = {edge + 20.0f, 5.0f, 10.0f},
            .center = {edge + 10.0f, 5.0f, 0.0f}, .radius = 10.0f
        };
    return wsmod_arrival(&g_views, &body, view_distance, size_distance);
}

/// Whether two numbers are the same but for rounding.
///
/// @param first   One.
/// @param second  The other.
/// @return True if they are.
static bool about(const float first, const float second) {
    return fabsf(first - second) < 0.01f;
}

/// By the view distance: 40 m/s are 20 m in the time a thing takes to come up.
static void test_view_distance() {
    // at 144 frames a second, at 30, and at so many that not each is kept
    const double frames_ms[] = {7.0, 33.0, 0.5};
    for (size_t i = 0; i < sizeof frames_ms / sizeof frames_ms[0]; i++) {
        start_over();
        const float x = travel(0.0f, 40.0f, 2000.0, frames_ms[i]);
        CHECK(about(solid(x + REACH, REACH, ANYWHERE), 0.0f));
        CHECK(about(solid(x + REACH - 5.0f, REACH, ANYWHERE), 0.25f));
        CHECK(about(solid(x + REACH - 15.0f, REACH, ANYWHERE), 0.75f));
        CHECK(solid(x + REACH - 21.0f, REACH, ANYWHERE) == 1.0f);
        CHECK(solid(x + 5.0f, REACH, ANYWHERE) == 1.0f);
        CHECK(solid(x - 10.0f, REACH, ANYWHERE) == 1.0f); // they stand in it
        CHECK(solid(x + REACH + 1.0f, REACH, ANYWHERE) == 0.0f);
        // what is left behind goes the same way: its far edge is 20 m nearer
        CHECK(solid(x - 20.0f - REACH + 1.0f, REACH, ANYWHERE) == 1.0f);
        CHECK(about(solid(x - 20.0f - REACH - 5.0f, REACH, ANYWHERE), 0.75f));
        CHECK(about(solid(x - 20.0f - REACH - 15.0f, REACH, ANYWHERE), 0.25f));
        CHECK(solid(x - 20.0f - REACH - 21.0f, REACH, ANYWHERE) == 0.0f);
        // and what they pass at the side was in reach before
        const WSModBody beside = {.min = {x + 10.0f, -5.0f, REACH - 5.0f}, .max = {x + 30.0f, 5.0f, REACH + 15.0f}};
        CHECK(wsmod_arrival(&g_views, &beside, REACH, ANYWHERE) == 1.0f);
    }
}

/// By the size on the screen, which the camera's distance to the center says.
static void test_size() {
    start_over();
    const float x = travel(0.0f, 40.0f, 2000.0, 7.0);
    const float eye = x - 10.0f;
    CHECK(about(solid(eye + 300.0f - 10.0f - 5.0f, REACH, 300.0f), 0.25f));
    CHECK(solid(eye + 300.0f - 10.0f - 21.0f, REACH, 300.0f) == 1.0f);
    // the later of both counts
    const float edge = x + REACH - 15.0f;
    CHECK(about(solid(edge, REACH, edge + 10.0f - eye + 5.0f), 0.25f));
    CHECK(about(solid(edge, REACH, edge + 10.0f - eye + 17.0f), 0.75f));
}

/// Whoever stops has all of it whole in that time, and nothing is new at first or after a jump.
static void test_standing() {
    start_over();
    float x = travel(0.0f, 40.0f, 10.0, 7.0);
    CHECK(solid(x + REACH - 0.1f, REACH, ANYWHERE) == 1.0f); // from where they came is not known
    x = travel(x, 40.0f, 2000.0, 7.0);
    const float edge = x + REACH - 5.0f;
    const float at_first = solid(edge, REACH, ANYWHERE);
    x = travel(x, 0.0f, 250.0, 7.0);
    const float later = solid(edge, REACH, ANYWHERE);
    CHECK(at_first < 0.3f && later > at_first && later < 1.0f);
    x = travel(x, 0.0f, 300.0, 7.0);
    CHECK(solid(edge, REACH, ANYWHERE) == 1.0f && g_views.moved == 0.0f);
    CHECK(solid(x + REACH + 1.0f, REACH, ANYWHERE) == 0.0f);
    x = travel(x + 5000.0f, 0.0f, 10.0, 7.0);
    CHECK(solid(x + REACH - 5.0f, REACH, ANYWHERE) == 1.0f);
    x = travel(x, 40.0f, 2000.0, 7.0);
    CHECK(about(solid(x + REACH - 5.0f, REACH, ANYWHERE), 0.25f)); // and on from there
}

int main() {
    test_view_distance();
    test_size();
    test_standing();
    return check_report();
}
