// land_patches.c - see land_patches.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patches.h"

#include "../../utils/numbers.h"
#include "../../utils/view_sides.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// The sides of the two kinds, in meters; the grid is that of the large ones.
static constexpr float SMALL_M = 64.0f;
static constexpr float LARGE_M = 128.0f;
/// How many large ones the inner square reaches from the middle, and the outer one.
static constexpr int32_t INNER = 8;
static constexpr int32_t OUTER = 17;
/// Ground that is not known can lie as low or as high as a file can say, in meters.
static constexpr float LOWEST_M = -WSMOD_LAND_LOWEST_M;
static constexpr float HIGHEST_M = 65535.0f / WSMOD_HEIGHTS_A_METER - WSMOD_LAND_LOWEST_M;

/// Whether a piece of land is outside the picture.
///
/// @param sides  The view's sides.
/// @param west   Its north-west corner, relative to the middle.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Its lowest ground, relative to the middle.
/// @param high   Its highest.
/// @return True if nothing of it is in the picture.
static bool out_of_view(const WSModViewSides* sides, const float west, const float north, const float side,
                        const float low, const float high) {
    const float min[3] = {west, low, north};
    const float max[3] = {west + side, high, north + side};
    return wsmod_view_box_outside(sides, min, max);
}

/// Whether anything of a patch can be seen. What costs least is asked first.
///
/// @param view   What by.
/// @param sides  The sides of what the camera sees.
/// @param west   Its corner, relative to the middle.
/// @param north  The same.
/// @param side   Its side.
/// @return True if so.
static bool can_be_seen(const WSModPatchView* view, const WSModViewSides* sides, const float west, const float north,
                        const float side) {
    const float nearest_x = wsmod_larger(wsmod_larger(west, -(west + side)), 0.0f);
    const float nearest_z = wsmod_larger(wsmod_larger(north, -(north + side)), 0.0f);
    const float furthest_x = wsmod_larger(-west, west + side);
    const float furthest_z = wsmod_larger(-north, north + side);
    if (nearest_x * nearest_x + nearest_z * nearest_z > WSMOD_LAND_END_M * WSMOD_LAND_END_M ||
        furthest_x * furthest_x + furthest_z * furthest_z < view->start * view->start) {
        return false;
    }
    const float up = view->middle[1];
    if (out_of_view(sides, west, north, side, LOWEST_M - up, HIGHEST_M - up)) {
        // whatever its ground is like
        return false;
    }
    const float at_x = view->middle[0] + west;
    const float at_z = view->middle[2] + north;
    float low = LOWEST_M;
    float high = HIGHEST_M;
    if (view->range(at_x, at_z, side, &low, &high) && out_of_view(sides, west, north, side, low - up, high - up)) {
        return false;
    }
    const float world_min[3] = {at_x, low, at_z};
    const float world_max[3] = {at_x + side, high, at_z + side};
    return !view->hidden(view->scene, world_min, world_max);
}

/// How far apart, in meters, two patches have to be for their order to matter, and how many such steps there are to the
/// furthest one: its distance is from the camera, which can be a little behind the player.
static constexpr float STEP_M = 64.0f;
#define STEPS 48

/// Which step from the camera a patch is in, by its nearest point along the ground.
///
/// @param view   What by.
/// @param patch  The patch.
/// @return The step.
static uint32_t step_of(const WSModPatchView* view, const float patch[4]) {
    const float x = wsmod_larger(wsmod_larger(patch[0] - view->eye[0], view->eye[0] - (patch[0] + patch[2])), 0.0f);
    const float z = wsmod_larger(wsmod_larger(patch[1] - view->eye[2], view->eye[2] - (patch[1] + patch[2])), 0.0f);
    const uint32_t step = (uint32_t)(sqrtf(x * x + z * z) / STEP_M);
    return step < STEPS ? step : STEPS - 1;
}

/// Goes through the grid of large ones; each in the inner square is four small ones. Then puts those chosen in the
/// order of their steps, by how many come before each step.
size_t wsmod_choose_patches(const WSModPatchView* view, WSModPatches* out) {
    const float west = floorf(view->middle[0] / LARGE_M + 0.5f) * LARGE_M - view->middle[0];
    const float north = floorf(view->middle[2] / LARGE_M + 0.5f) * LARGE_M - view->middle[2];
    out->inner[0] = west - (float)INNER * LARGE_M;
    out->inner[1] = north - (float)INNER * LARGE_M;
    out->inner[2] = west + (float)INNER * LARGE_M;
    out->inner[3] = north + (float)INNER * LARGE_M;
    WSModViewSides sides;
    wsmod_view_sides(view->to_clip, &sides);
    float chosen[WSMOD_MOST_PATCHES][4]; // 32 KB
    uint8_t steps[WSMOD_MOST_PATCHES];
    size_t starts[STEPS + 1] = {}; // of the next step, while they are counted
    size_t count = 0;
    for (int32_t z = -OUTER; z < OUTER; z++) {
        for (int32_t x = -OUTER; x < OUTER; x++) {
            const bool small = x >= -INNER && x < INNER && z >= -INNER && z < INNER;
            const float side = small ? SMALL_M : LARGE_M;
            for (int32_t i = 0; i < (small ? 4 : 1); i++) {
                const float at_x = west + (float)x * LARGE_M + (float)(i % 2) * SMALL_M;
                const float at_z = north + (float)z * LARGE_M + (float)(i / 2) * SMALL_M;
                if (count == WSMOD_MOST_PATCHES || !can_be_seen(view, &sides, at_x, at_z, side)) {
                    continue;
                }
                const float patch[4] = {at_x, at_z, side, small ? 1.0f : 0.0f};
                memcpy(chosen[count], patch, sizeof patch);
                steps[count] = (uint8_t)step_of(view, patch);
                starts[steps[count] + 1]++;
                count++;
            }
        }
    }
    for (size_t step = 0; step < STEPS; step++) {
        starts[step + 1] += starts[step];
    }
    for (size_t i = 0; i < count; i++) {
        const uint8_t step = steps[i];
        memcpy(out->patches[starts[step]], chosen[i], sizeof chosen[i]);
        starts[step]++;
    }
    return count;
}
