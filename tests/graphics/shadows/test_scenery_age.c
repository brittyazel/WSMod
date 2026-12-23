// test_scenery_age.c - host unit tests of `shadows`' `scenery_age`, with `reuse_rule` as shadow_reuse asks both
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/scenery_age.h"

/// What a run of frames came to.
typedef struct {
    uint64_t oldest_ms; ///< The oldest the scenery map got while it was shown.
    bool shown; ///< Whether it is shown at the end.
} Run;

/// Two seconds of frames: the scenery map drawn in each that uses the game's map again.
///
/// @param frame_ms  How long a frame takes.
/// @param degrees   How far the camera turns in each.
/// @param reuse_on  Whether the map may be used again at all.
/// @return What they came to.
static Run run(const uint64_t frame_ms, const float degrees, const bool reuse_on) {
    WSModSceneryAge age = {};
    WSModShadowReuse reuse = {};
    WSModShadowReuseCamera camera = {.projection = {0.9f, 2.1f}};
    uint64_t now = 100000;
    wsmod_scenery_age_drawn(&age, now);
    Run came = {.shown = true};
    uint64_t drawn = now;
    for (const uint64_t end = now + 2000; now < end; now += frame_ms) {
        // (a camera axis that swings to and fro by twice the angle's half is as far off as one that turns)
        const float side = degrees * 0.5f / 57.29578f;
        camera.along[0] = camera.along[0] > 0.0f ? -side : side;
        camera.along[2] = 1.0f;
        const WSModShadowReuseWish wish = wsmod_scenery_age_wish(&age, now);
        const WSModShadowReuseAnswer answer = wsmod_reuse_rule_step(&reuse, &camera, (double)now, reuse_on, wish);
        if (answer == WSMOD_SHADOW_REUSED || answer == WSMOD_SHADOW_REUSED_AS_WISHED) {
            if (answer == WSMOD_SHADOW_REUSED_AS_WISHED) {
                wsmod_scenery_age_given(&age, now);
            }
            wsmod_scenery_age_drawn(&age, now);
            drawn = now;
            came.shown = true;
        }
        else if (wsmod_scenery_age_map_drawn(&age, now)) {
            came.shown = false;
        }
        if (came.shown && now - drawn > came.oldest_ms) {
            came.oldest_ms = now - drawn;
        }
    }
    return came;
}

/// The map is kept fresh at any frame rate and with the camera turning, and forgotten when nothing draws it.
static void test_runs() {
    const Run usual = run(13, 0.0f, true);
    CHECK(usual.shown && usual.oldest_ms <= 26);
    const Run low = run(33, 0.0f, true);
    CHECK(low.shown && low.oldest_ms <= 170);
    const Run very_low = run(200, 0.0f, true);
    CHECK(very_low.shown && very_low.oldest_ms <= 400);
    const Run turning = run(13, 8.0f, true);
    CHECK(turning.shown && turning.oldest_ms > 200 && turning.oldest_ms <= 340);
    const Run never = run(13, 0.0f, false);
    CHECK(!never.shown && never.oldest_ms <= 620);
}

/// One long frame does not make the map old, and a frame that was given but could not draw it is not asked for again at
/// once.
static void test_one_frame() {
    WSModSceneryAge age = {};
    wsmod_scenery_age_drawn(&age, 1000);
    CHECK(!wsmod_scenery_age_map_drawn(&age, 9000));
    CHECK(wsmod_scenery_age_wish(&age, 1100) == WSMOD_SHADOW_REUSE_AS_USUAL);
    CHECK(wsmod_scenery_age_wish(&age, 1101) == WSMOD_SHADOW_REUSE_WANTED);
    CHECK(wsmod_scenery_age_wish(&age, 1301) == WSMOD_SHADOW_REUSE_NEEDED);
    wsmod_scenery_age_given(&age, 1301);
    CHECK(wsmod_scenery_age_wish(&age, 1314) == WSMOD_SHADOW_REUSE_AS_USUAL);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_runs();
    test_one_frame();
    return check_report();
}
