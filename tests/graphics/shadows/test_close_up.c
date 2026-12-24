// test_close_up.c - host unit tests of `shadows`' `close_up`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/close_up.h"

#include <math.h>
#include <string.h>

/// The game's matrix from the world to its shadow map's clip space, as read in a city (2026-12-22): x and z across the
/// ground, y up, the sun's rays slanted.
static const float GAME[4][4] = {
        {0.00915f, 0.0f, 0.0f, 0.0f},
        {0.00647f, -0.00647f, -0.000938f, 0.0f},
        {0.0f, -0.00915f, 0.0f, 0.0f},
        {-33.629f, -26.172f, 0.2106f, 1.0f},
    };
static constexpr float PLAYER[3] = {4231.0f, -804.0f, -2286.5f};
static constexpr unsigned TEXELS = 4096;

/// A point through a matrix.
///
/// @param matrix  The matrix.
/// @param point   The point.
/// @param clip    Receives x, y and the depth.
static void through(const float matrix[4][4], const float point[3], float clip[3]) {
    for (int i = 0; i < 3; i++) {
        clip[i] = point[0] * matrix[0][i] + point[1] * matrix[1][i] + point[2] * matrix[2][i] + matrix[3][i];
    }
}

/// The window spans the ground asked for with the player in its middle, to within a texel; what is up or down the sun's
/// ray from a point falls on the same place, at another depth.
static void test_place() {
    WSModCloseUp close_up;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    wsmod_close_up_apply(&close_up, matrix);
    float clip[3];
    through(matrix, PLAYER, clip);
    CHECK(near(clip[0], 0.0f, 0.01f) && near(clip[1], 0.0f, 0.01f) && near(clip[2], 0.5f, 0.01f));
    const float edge[3] = {PLAYER[0] + 13.0f, PLAYER[1], PLAYER[2] - 13.0f};
    through(matrix, edge, clip);
    CHECK(near(clip[0], 1.0f, 0.01f) && near(clip[1], 1.0f, 0.01f));
    const float higher[3] = {PLAYER[0] - 0.7071f * 40, PLAYER[1] + 40, PLAYER[2] - 0.7071f * 40};
    through(matrix, higher, clip);
    CHECK(near(clip[0], 0.0f, 0.02f) && near(clip[1], 0.0f, 0.02f) && near(clip[2], 0.25f, 0.01f));
}

/// With less room above than below: the depths begin and end where asked, and the player's ground is a quarter down.
static void test_uneven_depths() {
    WSModCloseUp close_up;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 80.0f, 25.0f, 75.0f, TEXELS, &close_up));
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    wsmod_close_up_apply(&close_up, matrix);
    float clip[3];
    through(matrix, PLAYER, clip);
    CHECK(near(clip[2], 0.25f, 0.01f));
    const float top[3] = {PLAYER[0], PLAYER[1] + 25.0f, PLAYER[2]};
    through(matrix, top, clip);
    CHECK(near(clip[2], 0.0f, 0.01f));
    const float bottom[3] = {PLAYER[0], PLAYER[1] - 75.0f, PLAYER[2]};
    through(matrix, bottom, clip);
    CHECK(near(clip[2], 1.0f, 0.01f));
}

/// The part of the window a box uses: around the middle for one at the player, grown by a second one to the side; what
/// its corners are drawn at lies in it; cut at the window's sides; nothing for a box that is not one.
static void test_use() {
    WSModCloseUp close_up;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    wsmod_close_up_apply(&close_up, matrix);
    float used[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    const float min[3] = {PLAYER[0] - 1.0f, PLAYER[1], PLAYER[2] - 0.5f};
    const float max[3] = {PLAYER[0] + 1.0f, PLAYER[1] + 2.0f, PLAYER[2] + 0.5f};
    wsmod_close_up_use(&close_up, GAME, max, min, 0.0f, used); // the wrong way round
    CHECK(used[0] == 1.0f && used[3] == 0.0f);
    wsmod_close_up_use(&close_up, GAME, min, max, 0.0f, used);
    CHECK(used[0] > 0.4f && used[1] > 0.4f && used[2] < 0.6f && used[3] < 0.6f);
    for (int corner = 0; corner < 8; corner++) {
        const float at[3] = {corner & 1 ? max[0] : min[0], corner & 2 ? max[1] : min[1], corner & 4 ? max[2] : min[2]};
        float clip[3];
        through(matrix, at, clip);
        const float u = 0.5f + clip[0] * 0.5f;
        const float v = 0.5f - clip[1] * 0.5f;
        CHECK(u > used[0] - 1e-3f && u < used[2] + 1e-3f && v > used[1] - 1e-3f && v < used[3] + 1e-3f);
    }
    const float before[4] = {used[0], used[1], used[2], used[3]};
    const float far_min[3] = {min[0] + 12.0f, min[1], min[2]};
    const float far_max[3] = {max[0] + 40.0f, max[1], max[2]};
    wsmod_close_up_use(&close_up, GAME, far_min, far_max, 0.5f, used);
    CHECK(used[0] == before[0] && used[2] == 1.0f && used[1] < before[1] && used[3] > before[3]);
}

/// Moving the player moves the window by whole texels from a point of the world near their height, so its place on them
/// is always the same.
static void test_whole_texels() {
    for (int step = 0; step < 50; step++) {
        const float at[3] = {PLAYER[0] + 0.0137f * (float)step, PLAYER[1], PLAYER[2] + 0.0211f * (float)step};
        WSModCloseUp close_up;
        CHECK(wsmod_close_up_place(GAME, at, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
        for (int axis = 0; axis < 2; axis++) {
            const double height = round((double)PLAYER[1] / 8.0) * 8.0;
            const double still = (double)GAME[3][axis] + height * (double)GAME[1][axis];
            const double texels = (still - close_up.centre[axis]) * close_up.scale * TEXELS / 2;
            CHECK(fabs(texels - round(texels)) < 1e-4);
        }
    }
}

/// The game's uv and depth of a point, looked up in the close-up: where its matrix puts it.
/// The game draws its map half a texel in and its uv has that in it: checked to a fifth of the close-up's texels, of
/// which half a game's texel is four.
static void test_lookup() {
    WSModCloseUp close_up;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    wsmod_close_up_apply(&close_up, matrix);
    constexpr float drawn_at[2] = {0.5f / 4096, 0.25f / 4096}; // the game's are the same: told apart here
    float window[4];
    float depth[2];
    wsmod_close_up_lookup(&close_up, drawn_at, window, depth);
    const float points[3][3] = {
            {PLAYER[0], PLAYER[1], PLAYER[2]}, {PLAYER[0] + 5, PLAYER[1] + 2, PLAYER[2] - 7},
            {PLAYER[0] - 9, PLAYER[1] - 1, PLAYER[2] + 3},
        };
    for (int i = 0; i < 3; i++) {
        float game[3];
        float ours[3];
        through(GAME, points[i], game);
        through(matrix, points[i], ours);
        const float u = 0.5f + game[0] * 0.5f + drawn_at[0];
        const float v = 0.5f - game[1] * 0.5f + drawn_at[1];
        CHECK(near(u * window[0] + window[1], 0.5f + ours[0] * 0.5f, 0.2f / (float)TEXELS));
        CHECK(near(v * window[0] + window[2], 0.5f - ours[1] * 0.5f, 0.2f / (float)TEXELS));
        CHECK(near(game[2] * depth[0] + depth[1], ours[2], 0.001f));
    }
}

/// How a box of a given half size, some way off across the ground and up, fits.
///
/// @param close_up  The close-up.
/// @param away      How far off along x, in metres.
/// @param up        How far up, moved back along the sun's ray so its shadow falls as far off.
/// @param half      Half its size.
/// @param edge      How much of the window along each side is its edge.
/// @return How it fits.
static WSModCloseUpFit fit(const WSModCloseUp* close_up, const float away, const float up, const float half,
                           const float edge) {
    const float middle[3] = {PLAYER[0] + away - up * 0.7071f, PLAYER[1] + up, PLAYER[2] - up * 0.7071f};
    const float min[3] = {middle[0] - half, middle[1] - half, middle[2] - half};
    const float max[3] = {middle[0] + half, middle[1] + half, middle[2] + half};
    return wsmod_close_up_fit(close_up, GAME, min, max, edge);
}

/// Inside with all of its shadow in the window, however high it is; overlapping at the edge; outside past it.
static void test_fit() {
    WSModCloseUp close_up;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    CHECK(fit(&close_up, 0.0f, 0.0f, 4.0f, 0.0f) == WSMOD_CLOSE_UP_INSIDE);
    CHECK(fit(&close_up, 0.0f, 30.0f, 4.0f, 0.0f) == WSMOD_CLOSE_UP_INSIDE);
    // a cube's shadow reaches 1.707 times its half size along x: up it leans that way too
    CHECK(fit(&close_up, 9.4f, 0.0f, 2.0f, 0.0f) == WSMOD_CLOSE_UP_INSIDE);
    CHECK(fit(&close_up, 9.8f, 0.0f, 2.0f, 0.0f) == WSMOD_CLOSE_UP_OVERLAPS);
    CHECK(fit(&close_up, 16.2f, 0.0f, 2.0f, 0.0f) == WSMOD_CLOSE_UP_OVERLAPS);
    CHECK(fit(&close_up, 16.6f, 0.0f, 2.0f, 0.0f) == WSMOD_CLOSE_UP_OUTSIDE);
    CHECK(fit(&close_up, 0.0f, 0.0f, 20.0f, 0.0f) == WSMOD_CLOSE_UP_OVERLAPS); // larger than the window
    // with 3 m of edge the window's middle reaches 10 m: 6.4 m off fits, 6.8 m is too near the side; what is outside
    // stays so
    constexpr float edge = 3.0f / 26.0f;
    CHECK(fit(&close_up, 6.4f, 0.0f, 2.0f, edge) == WSMOD_CLOSE_UP_INSIDE);
    CHECK(fit(&close_up, 6.8f, 0.0f, 2.0f, edge) == WSMOD_CLOSE_UP_OVERLAPS);
    CHECK(fit(&close_up, 16.2f, 0.0f, 2.0f, edge) == WSMOD_CLOSE_UP_OVERLAPS);
    CHECK(fit(&close_up, 16.6f, 0.0f, 2.0f, edge) == WSMOD_CLOSE_UP_OUTSIDE);
    const float empty[3] = {PLAYER[0], PLAYER[1], PLAYER[2]};
    CHECK(wsmod_close_up_fit(&close_up, GAME, empty, empty, 0.0f) == WSMOD_CLOSE_UP_OUTSIDE);
    const float not_a_number[3] = {NAN, 0, 0};
    CHECK(wsmod_close_up_fit(&close_up, GAME, not_a_number, PLAYER, 0.0f) == WSMOD_CLOSE_UP_OUTSIDE);
}

/// A view with perspective, an empty matrix or a place that is not a number is refused.
static void test_refused() {
    WSModCloseUp close_up;
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    matrix[2][3] = -1.0f;
    CHECK(!wsmod_close_up_place(matrix, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    constexpr float none[4][4] = {};
    CHECK(!wsmod_close_up_place(none, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
    const float nowhere[3] = {NAN, 0, 0};
    CHECK(!wsmod_close_up_place(GAME, nowhere, 26.0f, 80.0f, 80.0f, TEXELS, &close_up));
}

/// A close-up placed with this frame's matrix, for a map drawn with the last one's (moved, and with another range of
/// depths): a point's place in the last map becomes the one this frame's matrix gives it.
static void test_rebase() {
    float last[4][4];
    memcpy(last, GAME, sizeof last);
    last[3][0] += 0.0123f;
    last[3][1] -= 0.0077f;
    for (int row = 0; row < 3; row++) {
        last[row][2] *= 0.9f;
    }
    last[3][2] = 0.2806f;
    WSModCloseUp drawn;
    CHECK(wsmod_close_up_place(GAME, PLAYER, 26.0f, 80.0f, 80.0f, TEXELS, &drawn));
    float matrix[4][4];
    memcpy(matrix, GAME, sizeof matrix);
    wsmod_close_up_apply(&drawn, matrix);
    WSModCloseUp looked_up = drawn;
    CHECK(wsmod_close_up_rebase(&looked_up, GAME, last, PLAYER));
    float from_last[4][4];
    memcpy(from_last, last, sizeof from_last);
    wsmod_close_up_apply(&looked_up, from_last);
    const float point[3] = {PLAYER[0] + 3.0f, PLAYER[1] + 2.0f, PLAYER[2] - 5.0f};
    float want[3];
    float got[3];
    through(matrix, point, want);
    through(from_last, point, got);
    CHECK(fabsf(want[0]) > 0.1f && fabsf(want[1]) > 0.1f);
    // float matrices with offsets of 33 clip units: good to a few hundredths of a texel, but not better
    CHECK(near(got[0], want[0], 2e-4f) && near(got[1], want[1], 2e-4f) && near(got[2], want[2], 2e-4f));

    const WSModCloseUp before = looked_up;
    memcpy(last, GAME, sizeof last);
    for (int row = 0; row < 3; row++) { // another scale, the same for x and y
        last[row][0] *= 1.1f;
        last[row][1] *= 1.1f;
    }
    CHECK(!wsmod_close_up_rebase(&looked_up, GAME, last, PLAYER));
    float turned[4][4];
    memcpy(turned, GAME, sizeof turned);
    turned[2][0] = 0.004f; // at a right angle to x's own direction, so the scale stays 1
    CHECK(!wsmod_close_up_rebase(&looked_up, turned, GAME, PLAYER));
    constexpr float none[4][4] = {};
    CHECK(!wsmod_close_up_rebase(&looked_up, GAME, none, PLAYER));
    CHECK(looked_up.scale == before.scale && looked_up.centre[0] == before.centre[0] &&
        looked_up.depth_move == before.depth_move);
}

/// The height stays through a jump, from wherever the player stands; a climb changes it, to one near the player, and
/// coming back down a little does not change it again. The first time there is none to keep.
static void test_hold() {
    for (float ground = -20.0f; ground < 20.0f; ground += 0.5f) {
        float held = wsmod_close_up_hold(ground, INFINITY);
        CHECK(fabsf(held - ground) <= WSMOD_CLOSE_UP_HOLD_STEP_M / 2);
        int changes = 0;
        for (int i = 0; i < 60; i++) { // jumps of 6 m
            const float before = held;
            held = wsmod_close_up_hold(ground + 3.0f - 3.0f * cosf((float)i), held);
            changes += held != before;
        }
        CHECK(changes <= 1);
        CHECK(fabsf(held - ground) <= WSMOD_CLOSE_UP_HOLD_M);
    }
    CHECK(wsmod_close_up_hold(-802.0f, INFINITY) == wsmod_close_up_hold(-799.0f, INFINITY));
    CHECK(wsmod_close_up_hold(100.0f, 0.0f) >= 96.0f);
    CHECK(!isfinite(wsmod_close_up_hold(NAN, 0.0f))); // wsmod_close_up_place refuses it
    CHECK(wsmod_close_up_hold(5.0f, NAN) == 8.0f); // and it is not kept
}

/// The light turned a little between the two maps: at the player both show the same place, and 10 m up the same to a
/// few centimetres, though the matrices' origin is a kilometre away. Turned a lot, they do not go together.
static void test_rebase_turned() {
    constexpr float ground[4][4] = {
            {0.00915f, 0.0f, 0.0f, 0.0f}, {0.00647f, -0.00647f, -0.000872f, 0.0f}, {0.0f, -0.00915f, 0.0f, 0.0f},
            {-18.0f, -27.0f, 0.166f, 1.0f},
        };
    float turned[4][4];
    memcpy(turned, ground, sizeof turned);
    turned[1][0] += 0.00002f; // 2.4 mm a metre of height: a day in two minutes, at 100 frames a second
    turned[1][1] += 0.00001f;
    turned[3][0] += 0.05f;
    constexpr float player[3] = {2600.0f, -1040.0f, -2400.0f};
    WSModCloseUp drawn;
    CHECK(wsmod_close_up_place(ground, player, 26.0f, 80.0f, 80.0f, TEXELS, &drawn));
    float matrix[4][4];
    memcpy(matrix, ground, sizeof matrix);
    wsmod_close_up_apply(&drawn, matrix);
    WSModCloseUp looked_up = drawn;
    CHECK(wsmod_close_up_rebase(&looked_up, ground, turned, player));
    wsmod_close_up_apply(&looked_up, turned);
    const float overhead[3] = {player[0], player[1] + 10.0f, player[2]};
    const float* const points[2] = {player, overhead};
    for (int i = 0; i < 2; i++) {
        float want[3];
        float got[3];
        through(matrix, points[i], want);
        through(turned, points[i], got);
        const float most = (i == 0 ? 0.01f : 0.05f) / 13.0f; // metres; 13 are a clip unit
        CHECK(near(got[0], want[0], most) && near(got[1], want[1], most));
    }
    memcpy(turned, ground, sizeof turned);
    turned[1][0] += 0.0005f;
    looked_up = drawn;
    CHECK(!wsmod_close_up_rebase(&looked_up, ground, turned, player));
}

/// As the light turns, a kilometre below the world's height 0, the texels stay where they are on the ground at the
/// player's height: they are laid out from there.
static void test_still_as_light_turns() {
    constexpr float player[3] = {2600.0f, -1040.0f, -2400.0f}; // at one of the heights the texels are laid out from
    double first = 0.0;
    for (int step = 0; step < 50; step++) {
        const float turned = 0.00647f + 0.0000003f * (float)step; // an hour's sun, half a second at a time
        const float ground[4][4] = {
                {0.00915f, 0.0f, 0.0f, 0.0f}, {turned, -0.00647f, -0.000872f, 0.0f}, {0.0f, -0.00915f, 0.0f, 0.0f},
                {-18.0f, -27.0f, 0.166f, 1.0f},
            };
        WSModCloseUp close_up;
        CHECK(wsmod_close_up_place(ground, player, 80.0f, 25.0f, 75.0f, TEXELS, &close_up));
        const double at = (double)player[0] * (double)ground[0][0] + (double)player[1] * (double)ground[1][0] +
            (double)ground[3][0];
        const double texels = (at - close_up.centre[0]) * close_up.scale * TEXELS / 2;
        const double place = texels - floor(texels);
        first = step == 0 ? place : first;
        const double apart = fabs(place - first);
        CHECK(fmin(apart, 1.0 - apart) < 0.02);
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_place();
    test_uneven_depths();
    test_use();
    test_whole_texels();
    test_lookup();
    test_fit();
    test_refused();
    test_rebase();
    test_rebase_turned();
    test_still_as_light_turns();
    test_hold();
    return check_report();
}
