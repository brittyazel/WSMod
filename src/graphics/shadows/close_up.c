// close_up.c - the close-up's place, matrix and lookup (see close_up.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "close_up.h"

#include <math.h>
#include <stddef.h>

/// The heights a close-up's texels are laid out from: every so many metres.
static constexpr float STILL_STEP_M = 8.0f;

/// How much the light may have turned between two matrices, and their scale changed, as a share: a sun that crosses the
/// sky in a minute is well within it from one frame to the next.
static constexpr double MOST_TURN = 0.01;

/// A point's clip coordinate.
///
/// @param to_clip  The matrix.
/// @param point    The point.
/// @param column   0 for x, 1 for y, 2 for the depth.
/// @return It.
static double clip_of(const float to_clip[4][4], const float point[3], const int column) {
    return (double)point[0] * (double)to_clip[0][column] + (double)point[1] * (double)to_clip[1][column] +
        (double)point[2] * (double)to_clip[2][column] + (double)to_clip[3][column];
}

/// Held while near enough; then the nearest of the set heights, half a step off at most: another change takes at least
/// half a step more.
float wsmod_close_up_hold(const float height, const float held) {
    if (fabsf(height - held) <= WSMOD_CLOSE_UP_HOLD_M) {
        return held;
    }
    return roundf(height / WSMOD_CLOSE_UP_HOLD_STEP_M) * WSMOD_CLOSE_UP_HOLD_STEP_M;
}

/// The scale makes size_m of ground span clip space (2 units); the middle is moved to a whole texel from the origin's.
bool wsmod_close_up_place(const float to_clip[4][4], const float at[3], const float size_m, const float above_m,
                          const float below_m, const unsigned texels, WSModCloseUp* close_up) {
    const bool no_perspective = to_clip[0][3] == 0.0f && to_clip[1][3] == 0.0f && to_clip[2][3] == 0.0f &&
        fabsf(to_clip[3][3] - 1.0f) < 1e-3f;
    // clip units a metre across the ground (x and z in the world; y is up), and a metre along the depth
    const double across = fmax(hypot((double)to_clip[0][0], (double)to_clip[2][0]),
                               hypot((double)to_clip[0][1], (double)to_clip[2][1]));
    const double deep = sqrt((double)to_clip[0][2] * (double)to_clip[0][2] +
                             (double)to_clip[1][2] * (double)to_clip[1][2] +
                             (double)to_clip[2][2] * (double)to_clip[2][2]);
    const bool usable = size_m > 0.0f && above_m > 0.0f && below_m > 0.0f && texels > 0;
    if (!no_perspective || !(across > 0.0) || !(deep > 0.0) || !usable) {
        return false;
    }
    close_up->scale = 2.0 / ((double)size_m * across);
    const double texel = 2.0 / (double)texels / close_up->scale;
    // the texels lie as from a point near the player's height: from the world's origin, a kilometre above, they slid
    // over the ground as the light turned
    const float still[3] = {0.0f, roundf(at[1] / STILL_STEP_M) * STILL_STEP_M, 0.0f};
    for (int axis = 0; axis < 2; axis++) {
        const double origin = clip_of(to_clip, still, axis);
        close_up->centre[axis] = origin + round((clip_of(to_clip, at, axis) - origin) / texel) * texel;
    }
    // the depths from above_m above the point to below_m below it become 0 to 1
    const double range_m = (double)above_m + (double)below_m;
    close_up->depth_scale = 1.0 / (range_m * deep);
    close_up->depth_move = (double)above_m / range_m - clip_of(to_clip, at, 2) * close_up->depth_scale;
    return isfinite(close_up->scale) && isfinite(close_up->centre[0]) && isfinite(close_up->centre[1]) &&
        isfinite(close_up->depth_scale) && isfinite(close_up->depth_move);
}

/// The box's middle and half its size on each axis of the window.
WSModCloseUpFit wsmod_close_up_fit(const WSModCloseUp* close_up, const float to_clip[4][4], const float min[3],
                                   const float max[3], const float edge) {
    float middle[3];
    for (int i = 0; i < 3; i++) {
        if (!(min[i] < max[i]) || !isfinite(min[i]) || !isfinite(max[i])) {
            return WSMOD_CLOSE_UP_OUTSIDE;
        }
        middle[i] = (min[i] + max[i]) * 0.5f;
    }
    bool inside = true;
    for (int axis = 0; axis < 2; axis++) {
        double half = 0.0;
        for (int i = 0; i < 3; i++) {
            half += fabs((double)to_clip[i][axis]) * (double)(max[i] - min[i]) * 0.5;
        }
        half *= close_up->scale;
        const double away = fabs((clip_of(to_clip, middle, axis) - close_up->centre[axis]) * close_up->scale);
        if (away - half >= 1.0) {
            return WSMOD_CLOSE_UP_OUTSIDE;
        }
        inside = inside && away + half <= 1.0 - 2.0 * (double)edge; // the window is 2 across
    }
    return inside ? WSMOD_CLOSE_UP_INSIDE : WSMOD_CLOSE_UP_OVERLAPS;
}

/// The box's extent on each axis of clip space, as wsmod_close_up_fit has it, then in the map's uv (v is down).
void wsmod_close_up_use(const WSModCloseUp* close_up, const float to_clip[4][4], const float min[3],
                        const float max[3], const float margin_m, float used[4]) {
    float middle[3];
    float half_size[3];
    for (int i = 0; i < 3; i++) {
        if (!(min[i] < max[i]) || !isfinite(min[i]) || !isfinite(max[i])) {
            return;
        }
        middle[i] = (min[i] + max[i]) * 0.5f;
        half_size[i] = (max[i] - min[i]) * 0.5f + margin_m;
    }
    for (int axis = 0; axis < 2; axis++) {
        double half = 0.0;
        for (int i = 0; i < 3; i++) {
            half += fabs((double)to_clip[i][axis]) * (double)half_size[i];
        }
        half *= close_up->scale * 0.5;
        const double down = axis == 1 ? -0.5 : 0.5;
        const double at = 0.5 + (clip_of(to_clip, middle, axis) - close_up->centre[axis]) * close_up->scale * down;
        used[axis] = fminf(used[axis], (float)fmax(at - half, 0.0));
        used[axis + 2] = fmaxf(used[axis + 2], (float)fmin(at + half, 1.0));
    }
}

/// Each row's x, y and depth, moved by its share of w.
void wsmod_close_up_apply(const WSModCloseUp* close_up, float matrix[4][4]) {
    for (int row = 0; row < 4; row++) {
        const double w = (double)matrix[row][3];
        for (int axis = 0; axis < 2; axis++) {
            matrix[row][axis] = (float)(((double)matrix[row][axis] - close_up->centre[axis] * w) * close_up->scale);
        }
        matrix[row][2] = (float)((double)matrix[row][2] * close_up->depth_scale + close_up->depth_move * w);
    }
}

/// How one matrix's clip coordinate is worked out from the other's: from = to * scale + move.
///
/// @param from    The one.
/// @param to      The other.
/// @param column  0 for x, 1 for y, 2 for the depth.
/// @param scale   Receives the scale.
/// @param move    Receives what is added.
/// @return False if the two do not see that coordinate along the same line.
static bool relate(const float from[4][4], const float to[4][4], const float at[3], const int column, double* scale,
                   double* move) {
    constexpr int height = 1;
    double both = 0.0;
    double squared = 0.0;
    double whole = 0.0;
    for (int row = 0; row < 3; row++) {
        const double value = (double)to[row][column];
        whole += value * value;
        if (row == height && column < 2) {
            continue; // the scale is that across the ground: what a metre of height does goes by where the light is
        }
        both += (double)from[row][column] * value;
        squared += value * value;
    }
    if (!(squared > 0.0) || !(both > 0.0)) {
        return false;
    }
    *scale = both / squared;
    *move = clip_of(from, at, column) - clip_of(to, at, column) * *scale;
    double apart = 0.0;
    for (int row = 0; row < 3; row++) {
        const double gap = (double)from[row][column] - (double)to[row][column] * *scale;
        apart += gap * gap;
    }
    return isfinite(*move) && apart < MOST_TURN * MOST_TURN * *scale * *scale * whole;
}

/// x and y must keep one scale; the depth may have another (the game fits its range to the camera's height).
bool wsmod_close_up_rebase(WSModCloseUp* close_up, const float from[4][4], const float to[4][4], const float at[3]) {
    double scale[3];
    double move[3];
    for (int column = 0; column < 3; column++) {
        if (!relate(from, to, at, column, &scale[column], &move[column])) {
            return false;
        }
    }
    if (fabs(scale[0] - 1.0) > MOST_TURN || fabs(scale[1] - scale[0]) > 1e-4) {
        return false;
    }
    for (int axis = 0; axis < 2; axis++) {
        close_up->centre[axis] = (close_up->centre[axis] - move[axis]) / scale[axis];
    }
    close_up->scale *= scale[0];
    close_up->depth_move += move[2] * close_up->depth_scale;
    close_up->depth_scale *= scale[2];
    return true;
}

/// The game's u is x / 2 + 0.5 and its v is 0.5 - y / 2, each plus `drawn_at`.
void wsmod_close_up_lookup(const WSModCloseUp* close_up, const float drawn_at[2], float window[4], float depth[2]) {
    const double middle_u = 0.5 + (double)drawn_at[0]; // where the game's lookup has its map's middle
    const double middle_v = 0.5 + (double)drawn_at[1];
    window[0] = (float)close_up->scale;
    window[1] = (float)(0.5 - close_up->scale * (middle_u + 0.5 * close_up->centre[0]));
    window[2] = (float)(0.5 - close_up->scale * (middle_v - 0.5 * close_up->centre[1]));
    window[3] = 0.0f;
    depth[0] = (float)close_up->depth_scale;
    depth[1] = (float)close_up->depth_move;
}
