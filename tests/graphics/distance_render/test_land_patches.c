// test_land_patches.c - host unit tests of `distance_render`'s `land_patches`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/land_patches.h"

#include <math.h>

static WSModPatches g_patches;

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
        found += x >= patch[0] && x < patch[0] + patch[2] && z >= patch[1] && z < patch[1] + patch[2];
    }
    return found;
}

/// All land from the start on that is in front of the camera is there, once, wherever the player is and looks.
static void test_covered() {
    static const float middles[][3] = {{4073.2f, -1042.0f, -4051.9f}, {0.0f, 0.0f, 0.0f}, {-64.0f, 5.0f, 63.9f}};
    for (size_t m = 0; m < 3; m++) {
        for (int turn = 0; turn < 8; turn++) {
            const float round = (float)turn * 0.7853982f;
            const float down = turn % 2 ? -0.6f : 0.0f;
            const float level = sqrtf(1.0f - down * down);
            const WSModPatchView view = {
                    .middle = {middles[m][0], middles[m][1], middles[m][2]},
                    .eye = {-10.0f * sinf(round), 3.0f, -10.0f * cosf(round)},
                    .forward = {sinf(round) * level, down, cosf(round) * level}, .start = 450.0f,
                };
            const size_t count = wsmod_choose_patches(&view, &g_patches);
            CHECK(count > 100 && count < WSMOD_MOST_PATCHES);
            for (float distance = 450.0f; distance < WSMOD_LAND_END_M; distance += 97.3f) {
                for (float aside = -1.5f; aside <= 1.5f; aside += 0.25f) {
                    const float x = distance * sinf(round + aside);
                    const float z = distance * cosf(round + aside);
                    CHECK(patches_at(count, x, z) == 1);
                }
            }
            CHECK(patches_at(count, 0.0f, 0.0f) == 0); // near the player none is needed
        }
    }
}

/// The patches lie on one grid in the world, and the inner square is exactly that of the small ones.
static void test_grid() {
    const WSModPatchView view = {.middle = {1000.5f, 0.0f, -777.25f}, .forward = {0.0f, 1.0f, 0.0f}, .start = 0.0f};
    const size_t count = wsmod_choose_patches(&view, &g_patches);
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

/// What is behind the camera is left out, unless it looks down or up.
static void test_behind() {
    const WSModPatchView level = {.forward = {0.0f, 0.0f, 1.0f}, .start = 450.0f};
    const size_t half = wsmod_choose_patches(&level, &g_patches);
    CHECK(patches_at(half, 0.0f, -1000.0f) == 0 && patches_at(half, 0.0f, 1000.0f) == 1);
    const WSModPatchView down = {.forward = {0.0f, -1.0f, 0.0f}, .start = 450.0f};
    const size_t all = wsmod_choose_patches(&down, &g_patches);
    CHECK(patches_at(all, 0.0f, -1000.0f) == 1 && all > half + half / 2);
}

/// Says that what lies further east than its context is hidden.
///
/// @param context  A float: how far.
/// @param west     The patch's corner.
/// @param north    Unused.
/// @param side     Its side.
/// @return True if all of it lies there.
static bool hidden_in_the_east(const void* context, const float west, [[maybe_unused]] const float north,
                               const float side) {
    CHECK(side == 64.0f || side == 128.0f);
    return west >= *(const float*)context;
}

/// What is hidden is left out, and nothing else; if all is, there is none.
static void test_hidden() {
    WSModPatchView view = {.forward = {0.0f, 0.0f, 1.0f}, .start = 450.0f};
    const size_t all = wsmod_choose_patches(&view, &g_patches);
    const float from = 256.0f;
    view.hidden = hidden_in_the_east;
    view.context = &from;
    const size_t rest = wsmod_choose_patches(&view, &g_patches);
    CHECK(rest > 0 && rest < all);
    CHECK(patches_at(rest, 300.0f, 1000.0f) == 0 && patches_at(rest, 200.0f, 1000.0f) == 1);
    const float everywhere = -10000.0f;
    view.context = &everywhere;
    CHECK(wsmod_choose_patches(&view, &g_patches) == 0);
}

/// The nearest to the camera come first, whichever way it looks and wherever it is from the player.
static void test_order() {
    for (int turn = 0; turn < 4; turn++) {
        const float round = (float)turn * 1.5707964f;
        const WSModPatchView view = {
                .eye = {40.0f, 0.0f, -25.0f}, .forward = {sinf(round), 0.0f, cosf(round)}, .start = 450.0f,
            };
        const size_t count = wsmod_choose_patches(&view, &g_patches);
        CHECK(count > 100);
        float last = 0.0f;
        for (size_t i = 0; i < count; i++) {
            const float* patch = g_patches.patches[i];
            const float x = fminf(fmaxf(view.eye[0], patch[0]), patch[0] + patch[2]) - view.eye[0];
            const float z = fminf(fmaxf(view.eye[2], patch[1]), patch[1] + patch[2]) - view.eye[2];
            const float distance = hypotf(x, z);
            CHECK(distance >= last - 0.01f);
            last = distance;
        }
    }
}

/// A camera that looks along z, 90 degrees wide and high: x and y over z.
static const float LOOKS_ALONG_Z[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, -0.1f}, {0, 0, 1, 0}};

/// Tells whether a cube is out of its view.
///
/// @param x     The cube's middle.
/// @param y     The same.
/// @param z     The same.
/// @param half  Half its side.
/// @return What is said of it.
static bool cube_out(const float x, const float y, const float z, const float half) {
    const float min[3] = {x - half, y - half, z - half};
    const float max[3] = {x + half, y + half, z + half};
    return wsmod_box_out_of_view(LOOKS_ALONG_Z, min, max);
}

/// What is past a side or behind is out; what reaches in, or is all around the camera, is not.
static void test_out_of_view() {
    CHECK(!cube_out(0, 0, 100, 10));
    CHECK(cube_out(0, 0, -100, 10));
    CHECK(cube_out(200, 0, 100, 10) && cube_out(-200, 0, 100, 10));
    CHECK(cube_out(0, 200, 100, 10) && cube_out(0, -200, 100, 10));
    CHECK(!cube_out(105, 0, 100, 10) && !cube_out(0, -105, 100, 10));
    CHECK(!cube_out(0, 0, 0, 10));
    CHECK(!cube_out(0, 0, 100, 1000)); // larger than the picture: no corner is in it
}

/// A depth from the game's projection (near 0.1 m, far 3 km) comes back as the metres it was made from, whichever way
/// round the view's z goes, in the numbers a shader has.
static void test_depth_scale() {
    for (float ahead = -1.0f; ahead <= 1.0f; ahead += 2.0f) {
        const float projection[4][4] = {
                {0.9f, 0, 0, 0}, {0, 2.1f, 0, 0}, {0, 0, 1.0000325f * ahead, ahead}, {0, 0, -0.10000326f, 0},
            };
        float scale[2];
        wsmod_land_depth_scale(projection, scale);
        for (float metres = 5.0f; metres < 700.0f; metres += 7.0f) {
            const float z = metres * ahead;
            const float depth =
                (float)(((double)z * (double)projection[2][2] + (double)projection[3][2]) / (double)metres);
            const float back = scale[1] / (depth - scale[0]);
            CHECK(fabsf(back - metres) < 0.1f + metres * 0.0005f);
        }
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_covered();
    test_grid();
    test_behind();
    test_hidden();
    test_out_of_view();
    test_order();
    test_depth_scale();
    return check_report();
}
