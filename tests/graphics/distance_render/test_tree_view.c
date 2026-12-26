// test_tree_view.c - host unit tests of `distance_render`'s `tree_view`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/tree_view.h"

#include <math.h>
#include <string.h>

static float g_solid; ///< How solid the game's own trees are.
static const bool READY[2] = {true, false};
static const WSModTreeReach REACH = {.low = -1.0f, .high = 19.0f, .wide = 4.0f};

/// Tells it.
static float solid([[maybe_unused]] const WSModBody* body) {
    return g_solid;
}

/// Looks along the third axis from the middle of the world, as wide as it is far.
///
/// @return That view.
static WSModTreeView ahead() {
    const WSModTreeView view = {
            .to_clip = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {}, {0.0f, 0.0f, 1.0f, 0.0f}},
            .far_m = 2000.0f, .solid = solid, .ready = READY,
        };
    return view;
}

/// Puts a tree somewhere.
///
/// @param x      How far east.
/// @param z      And south.
/// @param angle  How far it is turned round its trunk.
/// @param kind   Its kind.
/// @return It.
static WSModTree tree_at(const float x, const float z, const float angle, const uint32_t kind) {
    const WSModTreePlace place = {
            .at = {x, 10.0f, z}, .turn = {0.0f, sinf(angle / 2.0f), 0.0f, cosf(angle / 2.0f)}, .scale = 2.0f,
            .tint = {0.1f, 0.2f, 0.3f},
        };
    return wsmod_tree_at(&place, &REACH, kind);
}

/// The room of an upright tree, and of one that lies along the first axis.
static void test_room() {
    const WSModTree upright = tree_at(100.0f, 50.0f, 1.0f, 0);
    CHECK(near(upright.body.min[0], 92.0f, 0.01f) && near(upright.body.max[2], 58.0f, 0.01f));
    CHECK(near(upright.body.min[1], 8.0f, 0.01f) && near(upright.body.max[1], 48.0f, 0.01f));
    CHECK(upright.height == 40.0f && upright.half == 8.0f && near(upright.foot[1], 8.0f, 0.01f));
    CHECK(near(upright.body.radius, 2.0f * sqrtf(116.0f), 0.01f));
    const WSModTreePlace lying = {.turn = {0.0f, 0.0f, -sqrtf(0.5f), sqrtf(0.5f)}, .scale = 1.0f};
    const WSModTree log = wsmod_tree_at(&lying, &REACH, 0);
    CHECK(near(log.body.min[0], -1.0f, 0.01f) && near(log.body.max[0], 19.0f, 0.01f));
    CHECK(near(log.body.max[1], 4.0f, 0.01f) && near(log.body.max[2], 4.0f, 0.01f));
}

/// Those in the picture, near enough, of a kind that has its pictures, for which there is room.
static void test_chosen() {
    const WSModTreeView view = ahead();
    WSModTreeDrawn drawn[4];
    const WSModTree trees[] = {
            tree_at(0.0f, 1000.0f, 0.0f, 0), tree_at(0.0f, 1000.0f, 0.0f, 1), tree_at(0.0f, -1000.0f, 0.0f, 0),
            tree_at(1100.0f, 1000.0f, 0.0f, 0), tree_at(1005.0f, 1000.0f, 0.0f, 0), tree_at(0.0f, 2001.0f, 0.0f, 0),
        };
    g_solid = 0.0f;
    CHECK(wsmod_choose_trees(&view, trees, 6, drawn, 4) == 2);
    CHECK(drawn[0].foot[0] == 0.0f && near(drawn[0].foot[1], 8.0f, 0.01f) && drawn[0].foot[2] == 1000.0f);
    CHECK(drawn[0].opacity == 1.0f && drawn[0].half == 8.0f && drawn[0].height == 40.0f && drawn[0].tint[1] == 0.2f);
    CHECK(drawn[1].foot[0] == 1005.0f);
    CHECK(wsmod_choose_trees(&view, trees, 6, drawn, 1) == 1);
}

/// It goes as the game's own comes, and stays whole until that is half there.
static void test_solid() {
    const WSModTreeView view = ahead();
    WSModTreeDrawn drawn[1];
    const WSModTree tree = tree_at(0.0f, 500.0f, 0.0f, 0);
    g_solid = 0.5f;
    CHECK(wsmod_choose_trees(&view, &tree, 1, drawn, 1) == 1 && drawn[0].opacity == 1.0f);
    g_solid = 0.75f;
    CHECK(wsmod_choose_trees(&view, &tree, 1, drawn, 1) == 1 && drawn[0].opacity == 0.5f);
    g_solid = 1.0f;
    CHECK(wsmod_choose_trees(&view, &tree, 1, drawn, 1) == 0);
    g_solid = 0.0f;
}

/// The side that is seen: that of the model's own direction to the camera.
static void test_sides() {
    WSModTreeView view = ahead();
    WSModTreeDrawn drawn[1];
    constexpr float eighth = 0.78539816f;
    for (int side = 0; side < WSMOD_TREE_SIDES; side++) {
        for (int turned = 0; turned < WSMOD_TREE_SIDES; turned++) {
            const float angle = eighth * (float)turned;
            const WSModTree tree = tree_at(0.0f, 500.0f, angle, 0);
            // the model's direction to this side, turned as the tree is: about the upright axis, from the third to the
            // first
            const float way[2] = {cosf(eighth * (float)side), sinf(eighth * (float)side)};
            view.eye[0] = 100.0f * (way[0] * cosf(angle) + way[1] * sinf(angle));
            view.eye[2] = 500.0f + 100.0f * (way[1] * cosf(angle) - way[0] * sinf(angle));
            CHECK(wsmod_choose_trees(&view, &tree, 1, drawn, 1) == 1 && drawn[0].picture == (float)side);
        }
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_room();
    test_chosen();
    test_solid();
    test_sides();
    return check_report();
}
