// test_sinking.c - host unit tests of `shadows`' `sinking`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/sinking.h"

#include <math.h>

static int g_lift;
static int g_crates[WSMOD_SINKING_THINGS + 8];

/// Lets a lift go for some frames, the maps drawn in turn.
///
/// @param sinking  What is remembered.
/// @param height   Where it is; receives where it is then.
/// @param step     How far up it goes in a frame.
/// @param frames   For how many.
static void go(WSModSinking* sinking, float* height, const float step, const int frames) {
    for (int i = 0; i < frames; i++) {
        *height += step;
        wsmod_sinking_see(sinking, &g_lift, *height);
        wsmod_sinking_frame(sinking, i % 2 == 0 ? WSMOD_SINKING_GAMES : WSMOD_SINKING_SCENERY);
    }
}

/// Whether both maps are allowed this much.
///
/// @param sinking  What is remembered.
/// @param meters   So much.
/// @return True if so.
static bool allowed(const WSModSinking* sinking, const float meters) {
    return fabsf(wsmod_sinking_allowed(sinking, WSMOD_SINKING_GAMES) - meters) < 1e-3f &&
        fabsf(wsmod_sinking_allowed(sinking, WSMOD_SINKING_SCENERY) - meters) < 1e-3f;
}

/// Down it is allowed for, in every frame the same; up and at rest not.
static void test_down_only() {
    WSModSinking sinking = {};
    float height = 100.0f;
    go(&sinking, &height, 0.0f, 6);
    CHECK(allowed(&sinking, 0.0f));
    go(&sinking, &height, -0.15f, 6);
    CHECK(allowed(&sinking, 0.15f));
    go(&sinking, &height, -0.15f, 1);
    CHECK(allowed(&sinking, 0.15f));
    go(&sinking, &height, 0.0f, WSMOD_SINKING_HELD_FRAMES + 2);
    CHECK(allowed(&sinking, 0.0f));
    go(&sinking, &height, 0.15f, 6);
    CHECK(allowed(&sinking, 0.0f));
}

/// A map that is not drawn for longer is allowed all of it, up to the most.
static void test_old_map() {
    WSModSinking sinking = {};
    float height = 100.0f;
    go(&sinking, &height, 0.0f, 2);
    for (int i = 1; i <= 30; i++) {
        wsmod_sinking_see(&sinking, &g_lift, height - 0.1f * (float)i);
        wsmod_sinking_frame(&sinking, WSMOD_SINKING_GAMES);
        CHECK(wsmod_sinking_allowed(&sinking, WSMOD_SINKING_GAMES) == 0.0f);
        const float expected = fminf(0.1f * (float)i, WSMOD_SINKING_MOST_M);
        CHECK(fabsf(wsmod_sinking_allowed(&sinking, WSMOD_SINKING_SCENERY) - expected) < 1e-3f);
    }
}

/// What is suddenly far below is somewhere else.
static void test_jump() {
    WSModSinking sinking = {};
    float height = 100.0f;
    go(&sinking, &height, 0.0f, 4);
    go(&sinking, &height, -50.0f, 1);
    CHECK(allowed(&sinking, 0.0f));
    go(&sinking, &height, -0.1f, 6);
    CHECK(allowed(&sinking, 0.1f));
}

/// What is only ever in one of the maps, as it is far off or behind the camera, says nothing of the other, however far
/// it goes down; and what comes into the other too counts there from then on.
static void test_in_one_map() {
    for (int only = 0; only < WSMOD_SINKING_MAPS; only++) {
        WSModSinking sinking = {};
        float height = 100.0f;
        for (int i = 0; i < 60; i++) {
            const WSModSinkingMap drawn = i % 2 == 0 ? WSMOD_SINKING_GAMES : WSMOD_SINKING_SCENERY;
            height -= 0.1f;
            if ((int)drawn == only) {
                wsmod_sinking_see(&sinking, &g_lift, height);
            }
            wsmod_sinking_frame(&sinking, drawn);
            CHECK(allowed(&sinking, 0.0f));
        }
        go(&sinking, &height, -0.1f, 6);
        CHECK(allowed(&sinking, 0.1f));
    }
}

/// Once it is on one list only, the map drawn without it is not allowed for it any more.
static void test_leaves_a_map() {
    WSModSinking sinking = {};
    float height = 100.0f;
    go(&sinking, &height, -0.1f, 6);
    for (int i = 0; i < 40; i++) {
        height -= 0.1f;
        if (i % 2 == 0) {
            wsmod_sinking_see(&sinking, &g_lift, height);
        }
        wsmod_sinking_frame(&sinking, i % 2 == 0 ? WSMOD_SINKING_GAMES : WSMOD_SINKING_SCENERY);
    }
    CHECK(allowed(&sinking, 0.0f));
}

/// Things that are gone make room for others.
static void test_room() {
    WSModSinking sinking = {};
    for (size_t i = 0; i < sizeof g_crates / sizeof g_crates[0]; i++) {
        wsmod_sinking_see(&sinking, &g_crates[i], 1.0f);
    }
    CHECK(sinking.count == WSMOD_SINKING_THINGS && sinking.full);
    for (int i = 0; i < 40; i++) {
        wsmod_sinking_frame(&sinking, WSMOD_SINKING_GAMES);
    }
    CHECK(sinking.count == 0);
    float height = 100.0f;
    go(&sinking, &height, -0.1f, 6);
    CHECK(sinking.count == 1 && allowed(&sinking, 0.1f));
}

int main() {
    test_down_only();
    test_old_map();
    test_jump();
    test_in_one_map();
    test_leaves_a_map();
    test_room();
    return check_report();
}
