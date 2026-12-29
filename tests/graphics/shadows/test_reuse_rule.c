// test_reuse_rule.c - host unit tests of `shadows`' `reuse_rule`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/reuse_rule.h"

#include <math.h>

/// A camera at a place, turned about the vertical.
///
/// @param degrees  How far it is turned.
/// @param x        Where it is along x, in meters.
/// @return The camera.
static WSModShadowReuseCamera camera_at(const float degrees, const float x) {
    const float angle = degrees / 57.29578f;
    const WSModShadowReuseCamera camera = {
            .along = {sinf(angle), 0.0f, cosf(angle)}, .eye = {x, 50.0f, -4000.0f}, .projection = {0.9f, 2.1f},
        };
    return camera;
}

/// With the camera still, every second frame uses the last one's map, and never one that is not there.
static void test_every_second() {
    WSModShadowReuse reuse = {};
    const WSModShadowReuseCamera camera = camera_at(30.0f, 0.0f);
    CHECK(wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_DRAWN_IN_TURN); // none drawn yet
    for (int i = 0; i < 5; i++) {
        CHECK(wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_REUSED);
        CHECK(wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_DRAWN_IN_TURN);
    }
    CHECK(wsmod_reuse_rule_step(&reuse, &camera, false) == WSMOD_SHADOW_DRAWN_IN_TURN);
    CHECK(wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_REUSED); // that frame drew one
}

/// What the rule does in the frame after a map was drawn.
///
/// @param drawn  The camera it was drawn for.
/// @param then   The next frame's.
/// @return The answer.
static WSModShadowReuseAnswer after(const WSModShadowReuseCamera drawn, const WSModShadowReuseCamera then) {
    WSModShadowReuse reuse = {};
    (void)wsmod_reuse_rule_step(&reuse, &drawn, true);
    return wsmod_reuse_rule_step(&reuse, &then, true);
}

/// A camera that turned, moved, or zoomed far draws the map again, as one that makes no sense does; a small change does
/// not.
static void test_camera() {
    const WSModShadowReuseCamera drawn = camera_at(100.0f, 10.0f);
    CHECK(after(drawn, camera_at(119.8f, 10.0f)) == WSMOD_SHADOW_REUSED);
    CHECK(after(drawn, camera_at(120.2f, 10.0f)) == WSMOD_SHADOW_DRAWN_CAMERA);
    CHECK(after(drawn, camera_at(79.8f, 10.0f)) == WSMOD_SHADOW_DRAWN_CAMERA);
    CHECK(after(drawn, camera_at(280.0f, 10.0f)) == WSMOD_SHADOW_DRAWN_CAMERA); // straight back
    CHECK(after(drawn, camera_at(100.0f, 10.9f)) == WSMOD_SHADOW_REUSED);
    CHECK(after(drawn, camera_at(100.0f, 11.1f)) == WSMOD_SHADOW_DRAWN_CAMERA);
    WSModShadowReuseCamera zoomed = drawn;
    zoomed.projection[1] = 2.2f;
    CHECK(after(drawn, zoomed) == WSMOD_SHADOW_DRAWN_CAMERA);
    WSModShadowReuseCamera not_a_number = drawn;
    not_a_number.eye[1] = NAN;
    CHECK(after(drawn, not_a_number) == WSMOD_SHADOW_DRAWN_CAMERA);
    const WSModShadowReuseCamera no_axis = {.projection = {0.9f, 2.1f}};
    CHECK(after(no_axis, no_axis) == WSMOD_SHADOW_DRAWN_CAMERA);
}

/// The turn is measured from the frame the map was drawn in, and drawing it for the camera starts the turns again.
static void test_turning() {
    WSModShadowReuse reuse = {};
    unsigned reused = 0;
    for (int i = 0; i < 100; i++) {
        // 1 degree a frame: every second one
        const WSModShadowReuseCamera camera = camera_at((float)i, 0.0f);
        if (wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_REUSED) {
            reused++;
        }
    }
    CHECK(reused == 50);
}

/// A fast turn, 10 degrees a frame, is no other than a slow one: every second frame.
static void test_fast_turn() {
    WSModShadowReuse reuse = {};
    unsigned reused = 0;
    for (int i = 0; i < 100; i++) {
        const WSModShadowReuseCamera camera = camera_at(10.0f * (float)i, 0.0f);
        if (wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_REUSED) {
            reused++;
        }
    }
    CHECK(reused == 50);
}

/// While the camera leaps on in every frame the map is used again after every WSMOD_SHADOW_REUSE_MOST_FOR_CAMERA frames
/// of its own, once, but not if it is not there; and a turn that was over before starts the count again.
static void test_long_turn() {
    WSModShadowReuse reuse = {};
    float turned = 0.0f;
    unsigned drawn = 0;
    unsigned most = 0;
    unsigned reused = 0;
    for (int i = 0; i < 240; i++) {
        // 25 degrees a frame
        turned += 25.0f;
        const WSModShadowReuseCamera camera = camera_at(turned, 0.0f);
        if (wsmod_reuse_rule_step(&reuse, &camera, true) == WSMOD_SHADOW_REUSED) {
            reused++;
            drawn = 0;
        }
        else {
            drawn++;
            most = drawn > most ? drawn : most;
        }
    }
    CHECK(most == WSMOD_SHADOW_REUSE_MOST_FOR_CAMERA + 1 && reused == 20); // and the one after it, in turn
    for (int i = 0; i < 30; i++) {
        turned += 25.0f;
        const WSModShadowReuseCamera camera = camera_at(turned, 0.0f);
        CHECK(wsmod_reuse_rule_step(&reuse, &camera, false) == WSMOD_SHADOW_DRAWN_IN_TURN);
    }
    const WSModShadowReuseCamera still = camera_at(turned, 0.0f);
    CHECK(wsmod_reuse_rule_step(&reuse, &still, true) == WSMOD_SHADOW_REUSED);
    CHECK(reuse.for_camera == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_every_second();
    test_camera();
    test_turning();
    test_fast_turn();
    test_long_turn();
    return check_report();
}
