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
/// @param x        Where it is along x, in metres.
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
    double now = 1000.0;
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_DRAWN_IN_TURN); // none drawn yet
    for (int i = 0; i < 5; i++) {
        now += 13.0;
        CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_REUSED);
        now += 13.0;
        CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_DRAWN_IN_TURN);
    }
    now += 13.0;
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, false) == WSMOD_SHADOW_DRAWN_IN_TURN);
    now += 13.0;
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_REUSED); // that frame drew one
}

/// A map too old is drawn again, which at a low frame rate is every frame; so is one from the future (another clock).
static void test_age() {
    const WSModShadowReuseCamera camera = camera_at(0.0f, 0.0f);
    WSModShadowReuse reuse = {};
    double now = 0.0;
    (void)wsmod_shadow_reuse_step(&reuse, &camera, now, true);
    for (int i = 0; i < 4; i++) {
        now += 25.0; // 40 frames a second
        CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_DRAWN_TOO_OLD);
    }
    now += 20.0; // 50 frames a second
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_REUSED);
    now += 20.0;
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_DRAWN_IN_TURN);
    CHECK(wsmod_shadow_reuse_step(&reuse, &camera, now - 5.0, true) == WSMOD_SHADOW_DRAWN_TOO_OLD);
}

/// What the rule does in the frame after a map was drawn, 13 ms later.
///
/// @param drawn  The camera it was drawn for.
/// @param then   The next frame's.
/// @return The answer.
static WSModShadowReuseAnswer after(const WSModShadowReuseCamera drawn, const WSModShadowReuseCamera then) {
    WSModShadowReuse reuse = {};
    (void)wsmod_shadow_reuse_step(&reuse, &drawn, 0.0, true);
    return wsmod_shadow_reuse_step(&reuse, &then, 13.0, true);
}

/// A camera that turned, moved or zoomed far draws the map again, as one that makes no sense does; a small change does
/// not.
static void test_camera() {
    const WSModShadowReuseCamera drawn = camera_at(100.0f, 10.0f);
    CHECK(after(drawn, camera_at(102.8f, 10.0f)) == WSMOD_SHADOW_REUSED);
    CHECK(after(drawn, camera_at(103.2f, 10.0f)) == WSMOD_SHADOW_DRAWN_CAMERA);
    CHECK(after(drawn, camera_at(96.8f, 10.0f)) == WSMOD_SHADOW_DRAWN_CAMERA);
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
    double now = 0.0;
    unsigned reused = 0;
    for (int i = 0; i < 100; i++) { // 4 degrees a frame: every frame draws
        const WSModShadowReuseCamera camera = camera_at(4.0f * (float)i, 0.0f);
        reused += wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_REUSED;
        now += 13.0;
    }
    CHECK(reused == 0);
    for (int i = 0; i < 100; i++) { // 1 degree a frame: every second one
        const WSModShadowReuseCamera camera = camera_at(400.0f + (float)i, 0.0f);
        reused += wsmod_shadow_reuse_step(&reuse, &camera, now, true) == WSMOD_SHADOW_REUSED;
        now += 13.0;
    }
    CHECK(reused == 50 || reused == 49);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_every_second();
    test_age();
    test_camera();
    test_turning();
    return check_report();
}
