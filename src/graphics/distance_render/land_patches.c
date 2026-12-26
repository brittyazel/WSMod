// land_patches.c - see land_patches.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_patches.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// The sides of the two kinds, in metres; the grid is that of the large ones.
static constexpr float SMALL_M = 64.0f;
static constexpr float LARGE_M = 128.0f;
/// How many large ones the inner square reaches from the middle, and the outer one.
static constexpr int32_t INNER = 8;
static constexpr int32_t OUTER = 17;
/// Ground that is not known can lie as low or as high as a file can say, in metres.
static constexpr float LOWEST_M = -WSMOD_LAND_LOWEST_M;
static constexpr float HIGHEST_M = 65535.0f / WSMOD_HEIGHTS_A_METRE - WSMOD_LAND_LOWEST_M;

/// The larger of two numbers. fmaxf is a call to a library, for what else it does with numbers that are none.
///
/// @param a  One.
/// @param b  The other.
/// @return The larger.
static inline float larger(const float a, const float b) {
    return a > b ? a : b;
}

/// The sides of what the camera sees: left, right, below, above and behind. How far inside each a place is, is a sum:
/// so much for each metre east, up and south, and a start. Below 0 it is past that side.
#define SIDES 5
typedef struct {
    float east[SIDES];
    float up[SIDES];
    float south[SIDES];
    float start[SIDES];
    float across[SIDES]; ///< And how much further than its middle the best corner of a square is, by half its side.
} Sides;

/// Finds them: x and y have to be between -w and w, and w in front of the camera.
///
/// @param to_clip  From a place to the screen.
/// @return They.
static Sides find_sides(const float to_clip[4][4]) {
    Sides sides;
    float* const slopes[4] = {sides.east, sides.up, sides.south, sides.start};
    for (size_t i = 0; i < 4; i++) {
        const float w = to_clip[3][i];
        slopes[i][0] = w + to_clip[0][i];
        slopes[i][1] = w - to_clip[0][i];
        slopes[i][2] = w + to_clip[1][i];
        slopes[i][3] = w - to_clip[1][i];
        slopes[i][4] = w;
    }
    for (size_t side = 0; side < SIDES; side++) {
        sides.across[side] = fabsf(sides.east[side]) + fabsf(sides.south[side]);
    }
    return sides;
}

/// Whether a piece of land is past one of the sides: the corner of the box around it that is furthest inside is.
///
/// @param sides  The sides.
/// @param west   Its north-west corner, relative to the middle.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Its lowest ground, relative to the middle.
/// @param high   Its highest.
/// @return True if nothing of it is in the picture.
static bool out_of_view(const Sides* sides, const float west, const float north, const float side, const float low,
                        const float high) {
    const float half = side * 0.5f;
    const float x = west + half;
    const float z = north + half;
    bool out = false;
    for (size_t i = 0; i < SIDES; i++) {
        const float level = sides->start[i] + sides->east[i] * x + sides->south[i] * z + sides->across[i] * half;
        out |= level + larger(sides->up[i] * low, sides->up[i] * high) < 0.0f;
    }
    return out;
}

/// Whether anything of a patch can be seen. What costs least is asked first.
///
/// @param view   What by.
/// @param sides  The sides of what the camera sees.
/// @param west   Its corner, relative to the middle.
/// @param north  The same.
/// @param side   Its side.
/// @return True if so.
static bool can_be_seen(const WSModPatchView* view, const Sides* sides, const float west, const float north,
                        const float side) {
    const float nearest_x = larger(larger(west, -(west + side)), 0.0f);
    const float nearest_z = larger(larger(north, -(north + side)), 0.0f);
    const float furthest_x = larger(-west, west + side);
    const float furthest_z = larger(-north, north + side);
    if (nearest_x * nearest_x + nearest_z * nearest_z > WSMOD_LAND_END_M * WSMOD_LAND_END_M ||
        furthest_x * furthest_x + furthest_z * furthest_z < view->start * view->start) {
        return false;
    }
    const float up = view->middle[1];
    if (out_of_view(sides, west, north, side, LOWEST_M - up, HIGHEST_M - up)) { // whatever its ground is like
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
    return !view->hidden(view->hidden_context, world_min, world_max);
}

/// How far apart, in metres, two patches have to be for their order to matter, and how many such steps there are to the
/// furthest one: its distance is from the camera, which can be a little behind the player.
static constexpr float STEP_M = 64.0f;
#define STEPS 48

/// Which step from the camera a patch is in, by its nearest point along the ground.
///
/// @param view   What by.
/// @param patch  The patch.
/// @return The step.
static uint32_t step_of(const WSModPatchView* view, const float patch[4]) {
    const float x = larger(larger(patch[0] - view->eye[0], view->eye[0] - (patch[0] + patch[2])), 0.0f);
    const float z = larger(larger(patch[1] - view->eye[2], view->eye[2] - (patch[1] + patch[2])), 0.0f);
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
    const Sides sides = find_sides(view->to_clip);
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
        memcpy(out->patches[starts[steps[i]]++], chosen[i], sizeof chosen[i]);
    }
    return count;
}
