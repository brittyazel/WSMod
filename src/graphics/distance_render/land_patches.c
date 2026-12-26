// land_patches.c - see land_patches.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patches.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

/// The depth is (z * p22 + p32) / (z * p23), and z * p23 the metres along the view (p23 is 1 or -1).
void wsmod_land_depth_scale(const float projection[4][4], float out[2]) {
    out[0] = projection[2][2] * projection[2][3];
    out[1] = projection[3][2];
}

/// Outside if all eight corners are past the same side: x or y beyond w, or w not in front of the camera.
bool wsmod_box_out_of_view(const float to_clip[4][4], const float min[3], const float max[3]) {
    uint32_t past_all = 0x1f; // a bit a side
    for (uint32_t corner = 0; corner < 8; corner++) {
        const float x = corner & 1 ? max[0] : min[0];
        const float y = corner & 2 ? max[1] : min[1];
        const float z = corner & 4 ? max[2] : min[2];
        float at[4];
        for (size_t row = 0; row < 4; row++) {
            at[row] = to_clip[row][0] * x + to_clip[row][1] * y + to_clip[row][2] * z + to_clip[row][3];
        }
        const uint32_t left = at[0] < -at[3] ? 1 : 0;
        const uint32_t right = at[0] > at[3] ? 2 : 0;
        const uint32_t below = at[1] < -at[3] ? 4 : 0;
        const uint32_t above = at[1] > at[3] ? 8 : 0;
        const uint32_t behind = at[3] <= 0.0f ? 16 : 0;
        past_all &= left | right | below | above | behind;
    }
    return past_all != 0;
}

/// A chosen patch.
typedef struct {
    float distance; ///< From the camera to its nearest point, along the ground, squared.
    float patch[4]; ///< As WSModPatches has it.
} Chosen;

/// How far a patch is from the camera.
///
/// @param view   What by.
/// @param west   Its corner, relative to the middle.
/// @param north  The same.
/// @param side   Its side.
/// @return The distance to its nearest point, along the ground, squared.
static float distance_to(const WSModPatchView* view, const float west, const float north, const float side) {
    const float x = fmaxf(fmaxf(west - view->eye[0], view->eye[0] - (west + side)), 0.0f);
    const float z = fmaxf(fmaxf(north - view->eye[2], view->eye[2] - (north + side)), 0.0f);
    return x * x + z * z;
}

/// Puts the nearer of two first (for qsort).
///
/// @param a  A Chosen.
/// @param b  Another.
/// @return Below 0 if a comes first, above 0 if b does.
static int nearer_first(const void* a, const void* b) {
    const Chosen* one = a;
    const Chosen* other = b;
    return (one->distance > other->distance) - (one->distance < other->distance);
}

/// Goes through the grid of large ones; each in the inner square is four small ones. Then sorts what it chose.
size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out) {
    const float west = floorf(view->middle[0] / LARGE_M + 0.5f) * LARGE_M - view->middle[0];
    const float north = floorf(view->middle[2] / LARGE_M + 0.5f) * LARGE_M - view->middle[2];
    out->inner[0] = west - (float)INNER * LARGE_M;
    out->inner[1] = north - (float)INNER * LARGE_M;
    out->inner[2] = west + (float)INNER * LARGE_M;
    out->inner[3] = north + (float)INNER * LARGE_M;
    Chosen chosen[WSMOD_MOST_PATCHES]; // 40 KB
    size_t count = 0;
    for (int32_t z = -OUTER; z < OUTER; z++) {
        for (int32_t x = -OUTER; x < OUTER; x++) {
            const bool small = x >= -INNER && x < INNER && z >= -INNER && z < INNER;
            const float side = small ? SMALL_M : LARGE_M;
            for (int32_t i = 0; i < (small ? 4 : 1); i++) {
                const float at_x = west + (float)x * LARGE_M + (float)(i % 2) * SMALL_M;
                const float at_z = north + (float)z * LARGE_M + (float)(i / 2) * SMALL_M;
                if (count < WSMOD_MOST_PATCHES && can_be_seen(view, at_x, at_z, side) &&
                    !(view->hidden && view->hidden(view->context, at_x, at_z, side))) {
                    chosen[count].distance = distance_to(view, at_x, at_z, side);
                    chosen[count].patch[0] = at_x;
                    chosen[count].patch[1] = at_z;
                    chosen[count].patch[2] = side;
                    chosen[count].patch[3] = small ? 1.0f : 0.0f;
                    count++;
                }
            }
        }
    }
    qsort(chosen, count, sizeof chosen[0], nearer_first);
    for (size_t i = 0; i < count; i++) {
        memcpy(out->patches[i], chosen[i].patch, sizeof out->patches[i]);
    }
    return count;
}
