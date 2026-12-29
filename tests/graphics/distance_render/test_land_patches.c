// test_land_patches.c - host unit tests of `distance_render`'s `land_patches`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/land_patches.h"

#include <math.h>
#include <string.h>

/// How wide and high what the camera sees is, as the tangents of half of it (a 3440x1440 picture, 50 degrees high).
static constexpr float WIDE = 1.114f;
static constexpr float HIGH = 0.4663f;

static WSModPatches g_patches;
static float g_low; ///< How low and high the ground lies everywhere; the same: it is not known.
static float g_high;

/// The ground.
static bool range([[maybe_unused]] const float west, [[maybe_unused]] const float north, const float side, float* low,
                  float* high) {
    CHECK(side == 64.0f || side == 128.0f);
    if (g_low == g_high) {
        return false;
    }
    *low = g_low;
    *high = g_high;
    return true;
}

/// Nothing is hidden.
static bool nothing_hidden([[maybe_unused]] const uint8_t* scene, [[maybe_unused]] const float min[3],
                           [[maybe_unused]] const float max[3]) {
    return false;
}

/// What begins further east than its scene, here a float, is hidden.
static bool hidden_in_the_east(const uint8_t* scene, const float min[3], const float max[3]) {
    CHECK(max[0] - min[0] == max[2] - min[2] && min[1] == g_low && max[1] == g_high);
    return min[0] >= *(const float*)scene;
}

/// Makes a camera with flat ground 100 m below it.
///
/// @param turn    How far around it looks: 0 to the south, a quarter circle to the east.
/// @param down    How far down it looks, both in radians.
/// @param middle  Where the player is.
/// @param eye     Where the camera is from there.
/// @return What to choose by.
static WSModPatchView look(const float turn, const float down, const float middle[3], const float eye[3]) {
    const float ahead[3] = {sinf(turn) * cosf(down), -sinf(down), cosf(turn) * cosf(down)};
    const float aside[3] = {cosf(turn), 0.0f, -sinf(turn)};
    const float up[3] = {sinf(turn) * sinf(down), cosf(down), cosf(turn) * sinf(down)};
    WSModPatchView view = {.start = 450.0f, .range = range, .hidden = nothing_hidden};
    memcpy(view.middle, middle, sizeof view.middle);
    memcpy(view.eye, eye, sizeof view.eye);
    const float* rows[4] = {aside, up, ahead, ahead};
    const float stretched[4] = {1.0f / WIDE, 1.0f / HIGH, 1.0f, 1.0f};
    for (size_t row = 0; row < 4; row++) {
        for (size_t axis = 0; axis < 3; axis++) {
            view.to_clip[row][axis] = rows[row][axis] * stretched[row];
            view.to_clip[row][3] -= view.to_clip[row][axis] * eye[axis];
        }
    }
    g_low = middle[1] - 101.0f;
    g_high = middle[1] - 100.0f;
    return view;
}

static const float AT[3] = {4073.2f, -1042.0f, -4051.9f};
static const float AT_THE_PLAYER[3] = {};

/// How many of the patches a point lies in.
///
/// @param count  How many patches there are.
/// @param x      The point, relative to the middle.
/// @param z      The same.
/// @return The number.
static int patches_at(const size_t count, const float x, const float z) {
    int found = 0;
    for (size_t i = 0; i < count; i++) {
        const float* patch = g_patches.patches[i];
        if (x >= patch[0] && x < patch[0] + patch[2] && z >= patch[1] && z < patch[1] + patch[2]) {
            found++;
        }
    }
    return found;
}

/// Whether a point of the ground is in the picture.
///
/// @param view  The camera.
/// @param x     The point, relative to the middle.
/// @param z     The same.
/// @return True if so.
static bool in_picture(const WSModPatchView* view, const float x, const float z) {
    float at[4];
    for (size_t row = 0; row < 4; row++) {
        const float* to = view->to_clip[row];
        at[row] = to[0] * x + to[1] * -100.0f + to[2] * z + to[3];
    }
    return at[3] > 0.0f && fabsf(at[0]) <= at[3] && fabsf(at[1]) <= at[3];
}

/// All land from the start on that is in the picture is there, once, wherever the player is and looks, and most of what
/// is not is left out.
static void test_covered() {
    static const float middles[][3] = {{4073.2f, -1042.0f, -4051.9f}, {0.0f, 0.0f, 0.0f}, {-64.0f, 5.0f, 63.9f}};
    static const float eye[3] = {-6.0f, 3.0f, 8.0f};
    for (size_t middle = 0; middle < 3; middle++) {
        for (int turn = 0; turn < 16; turn++) {
            const float down = (float)(turn % 4) * 0.2f;
            const WSModPatchView view = look((float)turn * 0.3926991f, down, middles[middle], eye);
            const size_t count = wsmod_choose_patches(&view, &g_patches);
            size_t seen = 0;
            for (float x = -2040.0f; x < 2048.0f; x += 23.7f) {
                for (float z = -2040.0f; z < 2048.0f; z += 23.7f) {
                    const float distance = hypotf(x, z);
                    const bool wanted = distance > 450.0f && distance < WSMOD_LAND_END_M && in_picture(&view, x, z);
                    CHECK(patches_at(count, x, z) == 1 || !wanted);
                    seen += wanted;
                }
            }
            float area = 0.0f;
            for (size_t i = 0; i < count; i++) {
                area += g_patches.patches[i][2] * g_patches.patches[i][2];
            }
            CHECK(area < (float)seen * 23.7f * 23.7f * 1.5f + 40.0f * 128.0f * 128.0f);
            CHECK(patches_at(count, 0.0f, 0.0f) == 0); // near the player none is needed
        }
    }
}

/// The patches lie on one grid in the world, and the inner square is exactly that of the small ones.
static void test_grid() {
    static const float middle[3] = {1000.5f, 0.0f, -777.25f};
    WSModPatchView view = look(0.0f, 1.5707f, middle, AT_THE_PLAYER);
    g_low = g_high; // not known: it can be seen anywhere
    view.start = 0.0f;
    const size_t count = wsmod_choose_patches(&view, &g_patches);
    CHECK(count > 100);
    for (size_t i = 0; i < count; i++) {
        const float* patch = g_patches.patches[i];
        const bool small = patch[3] > 0.0f;
        CHECK(patch[2] == (small ? 64.0f : 128.0f));
        CHECK(fmodf(patch[0] + 1000.5f, patch[2]) == 0.0f && fmodf(patch[1] - 777.25f, patch[2]) == 0.0f);
        const bool inside = patch[0] >= g_patches.inner[0] && patch[0] + patch[2] <= g_patches.inner[2] &&
            patch[1] >= g_patches.inner[1] && patch[1] + patch[2] <= g_patches.inner[3];
        CHECK(inside == small);
    }
}

/// Ground that is not known is drawn wherever it could show, and what is known only where it does: a camera that looks
/// level sees no ground far below it close by.
static void test_heights() {
    const WSModPatchView view = look(0.0f, 0.0f, AT, AT_THE_PLAYER);
    g_low -= 900.0f;
    g_high -= 900.0f;
    const size_t deep = wsmod_choose_patches(&view, &g_patches);
    CHECK(patches_at(deep, 0.0f, 900.0f) == 0);
    g_low = g_high;
    const size_t unknown = wsmod_choose_patches(&view, &g_patches);
    CHECK(unknown > deep && patches_at(unknown, 0.0f, 900.0f) == 1);
    CHECK(patches_at(unknown, 0.0f, -900.0f) == 0); // behind the camera all the same
}

/// What is hidden is left out, and nothing else; if all is, there is none.
static void test_hidden() {
    WSModPatchView view = look(0.0f, 0.0f, AT, AT_THE_PLAYER);
    const size_t all = wsmod_choose_patches(&view, &g_patches);
    const float from = AT[0] + 256.0f;
    view.hidden = hidden_in_the_east;
    view.scene = (const uint8_t*)&from;
    const size_t rest = wsmod_choose_patches(&view, &g_patches);
    CHECK(rest > 0 && rest < all);
    CHECK(patches_at(rest, 500.0f, 1000.0f) == 0 && patches_at(rest, 200.0f, 1000.0f) == 1);
    const float everywhere = -100000.0f;
    view.scene = (const uint8_t*)&everywhere;
    CHECK(wsmod_choose_patches(&view, &g_patches) == 0);
}

/// The nearest to the camera come first, to 64 m, whichever way it looks and wherever it is from the player.
static void test_order() {
    static const float eye[3] = {40.0f, 0.0f, -25.0f};
    for (int turn = 0; turn < 4; turn++) {
        const WSModPatchView view = look((float)turn * 1.5707964f, 0.0f, AT, eye);
        const size_t count = wsmod_choose_patches(&view, &g_patches);
        CHECK(count > 100);
        float furthest = 0.0f;
        for (size_t i = 0; i < count; i++) {
            const float* patch = g_patches.patches[i];
            const float x = fminf(fmaxf(eye[0], patch[0]), patch[0] + patch[2]) - eye[0];
            const float z = fminf(fmaxf(eye[2], patch[1]), patch[1] + patch[2]) - eye[2];
            const float distance = hypotf(x, z);
            CHECK(distance > furthest - 64.1f);
            furthest = fmaxf(furthest, distance);
        }
        CHECK(furthest > 1800.0f);
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_covered();
    test_grid();
    test_heights();
    test_hidden();
    test_order();
    return check_report();
}
