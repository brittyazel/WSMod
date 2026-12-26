// test_stand_in.c - host unit tests of `lod`'s `stand_in`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/stand_in.h"

#include <math.h>
#include <string.h>

static float g_solid; ///< How solid the game's own models are.
static const bool READY[2] = {true, false};
static const WSModObjectType TYPE = {.most_times_wider = 2.0f, .faces_up = 0.7f};
static const WSModModelReach REACH = {.low = -1.0f, .high = 19.0f, .wide = 4.0f};

/// Tells it.
static float solid([[maybe_unused]] const WSModBody* body) {
    return g_solid;
}

static bool g_hidden; ///< Whether something stands before everything.
static float g_box[2][3]; ///< The last box that was asked about.
static const uint8_t SCENE[1] = {};

/// Tells it.
static bool hidden(const uint8_t* scene, const float min[3], const float max[3]) {
    CHECK(scene == SCENE);
    memcpy(g_box[0], min, sizeof g_box[0]);
    memcpy(g_box[1], max, sizeof g_box[1]);
    return g_hidden;
}

/// Looks along the third axis from the middle of the world, as wide as it is far.
///
/// @return That view.
static WSModStandInView ahead() {
    const WSModStandInView view = {
            .to_clip = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {}, {0.0f, 0.0f, 1.0f, 0.0f}},
            .far_m = 2000.0f, .solid = solid, .hidden = hidden, .scene = SCENE, .ready = READY,
        };
    return view;
}

/// Puts a model somewhere.
///
/// @param x      How far east.
/// @param z      And south.
/// @param angle  How far it is turned round its trunk.
/// @param kind   Its kind.
/// @return It.
static WSModStandIn tree_at(const float x, const float z, const float angle, const uint32_t kind) {
    const WSModModelPlace place = {
            .at = {x, 10.0f, z}, .turn = {0.0f, sinf(angle / 2.0f), 0.0f, cosf(angle / 2.0f)}, .scale = 2.0f,
            .tint = {0.1f, 0.2f, 0.3f}, .type = &TYPE,
        };
    return wsmod_stand_in_at(&place, &REACH, kind);
}

/// The room of an upright model, and of one that lies along the first axis.
static void test_room() {
    const WSModStandIn upright = tree_at(100.0f, 50.0f, 1.0f, 0);
    CHECK(near(upright.body.min[0], 92.0f, 0.01f) && near(upright.body.max[2], 58.0f, 0.01f));
    CHECK(near(upright.body.min[1], 8.0f, 0.01f) && near(upright.body.max[1], 48.0f, 0.01f));
    CHECK(upright.height == 40.0f && upright.half == 8.0f && near(upright.foot[1], 8.0f, 0.01f));
    CHECK(near(upright.body.radius, 2.0f * sqrtf(116.0f), 0.01f));
    const WSModModelPlace lying = {.turn = {0.0f, 0.0f, -sqrtf(0.5f), sqrtf(0.5f)}, .scale = 1.0f, .type = &TYPE};
    const WSModStandIn log = wsmod_stand_in_at(&lying, &REACH, 0);
    CHECK(near(log.body.min[0], -1.0f, 0.01f) && near(log.body.max[0], 19.0f, 0.01f));
    CHECK(near(log.body.max[1], 4.0f, 0.01f) && near(log.body.max[2], 4.0f, 0.01f));
}

/// Those in the picture, near enough, of a kind that has its pictures, for which there is room.
static void test_chosen() {
    const WSModStandInView view = ahead();
    WSModStandInDrawn drawn[4];
    const WSModStandIn models[] = {
            tree_at(0.0f, 1000.0f, 0.0f, 0), tree_at(0.0f, 1000.0f, 0.0f, 1), tree_at(0.0f, -1000.0f, 0.0f, 0),
            tree_at(1100.0f, 1000.0f, 0.0f, 0), tree_at(1005.0f, 1000.0f, 0.0f, 0), tree_at(0.0f, 2001.0f, 0.0f, 0),
        };
    g_solid = 0.0f;
    CHECK(wsmod_choose_stand_ins(&view, models, 6, drawn, 4) == 2);
    CHECK(drawn[0].foot[0] == 0.0f && near(drawn[0].foot[1], 8.0f, 0.01f) && drawn[0].foot[2] == 1000.0f);
    CHECK(drawn[0].opacity == 1.0f && drawn[0].half == 8.0f && drawn[0].height == 40.0f && drawn[0].tint[1] == 0.2f);
    CHECK(drawn[0].faces_up == 0.7f);
    CHECK(drawn[1].foot[0] == 1005.0f);
    CHECK(wsmod_choose_stand_ins(&view, models, 6, drawn, 1) == 1);
}

/// It goes as the game's own comes, and stays whole until that is half there.
static void test_solid() {
    const WSModStandInView view = ahead();
    WSModStandInDrawn drawn[1];
    const WSModStandIn model = tree_at(0.0f, 500.0f, 0.0f, 0);
    g_solid = 0.5f;
    CHECK(wsmod_choose_stand_ins(&view, &model, 1, drawn, 1) == 1 && drawn[0].opacity == 1.0f);
    g_solid = 0.75f;
    CHECK(wsmod_choose_stand_ins(&view, &model, 1, drawn, 1) == 1 && drawn[0].opacity == 0.5f);
    g_solid = 1.0f;
    CHECK(wsmod_choose_stand_ins(&view, &model, 1, drawn, 1) == 0);
    g_solid = 0.0f;
}

/// What is hidden is left out, by the room its picture takes in the world.
static void test_hidden() {
    WSModStandInView view = ahead();
    view.middle[0] = 7.0f;
    WSModStandInDrawn drawn[1];
    const WSModStandIn tree = tree_at(0.0f, 500.0f, 0.0f, 0);
    CHECK(wsmod_choose_stand_ins(&view, &tree, 1, drawn, 1) == 1);
    CHECK(g_box[0][0] == -8.0f && g_box[1][0] == 8.0f && g_box[0][2] == 492.0f && g_box[1][2] == 508.0f);
    CHECK(near(g_box[0][1], 8.0f, 0.01f) && near(g_box[1][1], 48.0f, 0.01f));
    g_hidden = true;
    CHECK(wsmod_choose_stand_ins(&view, &tree, 1, drawn, 1) == 0);
    g_hidden = false;
}

/// The side that is seen: that of the model's own direction to the camera.
static void test_sides() {
    WSModStandInView view = ahead();
    WSModStandInDrawn drawn[1];
    constexpr float eighth = 0.78539816f;
    for (int side = 0; side < WSMOD_PICTURE_SIDES; side++) {
        for (int turned = 0; turned < WSMOD_PICTURE_SIDES; turned++) {
            const float angle = eighth * (float)turned;
            const WSModStandIn model = tree_at(0.0f, 500.0f, angle, 0);
            // the model's direction to this side, turned as the model is: about the upright axis, from the third to the
            // first
            const float way[2] = {cosf(eighth * (float)side), sinf(eighth * (float)side)};
            view.eye[0] = 100.0f * (way[0] * cosf(angle) + way[1] * sinf(angle));
            view.eye[2] = 500.0f + 100.0f * (way[1] * cosf(angle) - way[0] * sinf(angle));
            CHECK(wsmod_choose_stand_ins(&view, &model, 1, drawn, 1) == 1 && drawn[0].picture == (float)side);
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
    test_hidden();
    test_sides();
    return check_report();
}
