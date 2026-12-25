// land_patches.c - see land_patches.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patches.h"

#include <math.h>
#include <stdint.h>

/// The sides of the two kinds, in metres; the grid is that of the large ones.
static constexpr float SMALL_M = 64.0f;
static constexpr float LARGE_M = 128.0f;
/// How many large ones the inner square reaches from the middle, and the outer one.
static constexpr int32_t INNER = 8;
static constexpr int32_t OUTER = 17;
/// The land is nowhere higher or lower than the camera by more than this, in metres.
static constexpr float MOST_HEIGHT_M = 2048.0f;

/// Whether anything of a patch can be seen.
///
/// @param view  What by.
/// @param west  Its corner, relative to the middle.
/// @param north The same.
/// @param side  Its side.
/// @return False if it is too near, too far away or behind the camera.
static bool can_be_seen(const WSModPatchView* view, const float west, const float north, const float side) {
    const float nearest_x = fmaxf(fmaxf(west, -(west + side)), 0.0f);
    const float nearest_z = fmaxf(fmaxf(north, -(north + side)), 0.0f);
    const float furthest_x = fmaxf(fabsf(west), fabsf(west + side));
    const float furthest_z = fmaxf(fabsf(north), fabsf(north + side));
    if (hypotf(nearest_x, nearest_z) > WSMOD_LAND_END_M || hypotf(furthest_x, furthest_z) < view->start) {
        return false;
    }
    const float ahead_x = fmaxf((west - view->eye[0]) * view->forward[0],
                                (west + side - view->eye[0]) * view->forward[0]);
    const float ahead_z = fmaxf((north - view->eye[2]) * view->forward[2],
                                (north + side - view->eye[2]) * view->forward[2]);
    return ahead_x + ahead_z + MOST_HEIGHT_M * fabsf(view->forward[1]) > 0.0f;
}

/// Goes through the grid of large ones; each in the inner square is four small ones.
size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out) {
    const float west = floorf(view->middle[0] / LARGE_M + 0.5f) * LARGE_M - view->middle[0];
    const float north = floorf(view->middle[2] / LARGE_M + 0.5f) * LARGE_M - view->middle[2];
    out->inner[0] = west - (float)INNER * LARGE_M;
    out->inner[1] = north - (float)INNER * LARGE_M;
    out->inner[2] = west + (float)INNER * LARGE_M;
    out->inner[3] = north + (float)INNER * LARGE_M;
    size_t count = 0;
    for (int32_t z = -OUTER; z < OUTER; z++) {
        for (int32_t x = -OUTER; x < OUTER; x++) {
            const bool small = x >= -INNER && x < INNER && z >= -INNER && z < INNER;
            const float side = small ? SMALL_M : LARGE_M;
            for (int32_t i = 0; i < (small ? 4 : 1); i++) {
                const float at_x = west + (float)x * LARGE_M + (float)(i % 2) * SMALL_M;
                const float at_z = north + (float)z * LARGE_M + (float)(i / 2) * SMALL_M;
                if (count < WSMOD_MOST_PATCHES && can_be_seen(view, at_x, at_z, side)) {
                    out->patches[count][0] = at_x;
                    out->patches[count][1] = at_z;
                    out->patches[count][2] = side;
                    out->patches[count][3] = small ? 1.0f : 0.0f;
                    count++;
                }
            }
        }
    }
    return count;
}
