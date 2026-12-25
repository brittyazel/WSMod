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

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_covered();
    test_grid();
    test_behind();
    return check_report();
}
