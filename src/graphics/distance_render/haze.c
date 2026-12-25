// haze.c - making the haze thin (see haze.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "haze.h"

#include <math.h>

// in a scene's block, in floats: how far its shadows are lifted (1: none), and in metres where the haze starts and is
// complete, and the same of the fade that hides the edge of the drawn world; above 0 the camera is under water
static constexpr size_t SHADOW_LIFT = 0xad;
static constexpr size_t HAZE_START = 0xae;
static constexpr size_t HAZE_END = 0xaf;
static constexpr size_t EDGE_START = 0xbb;
static constexpr size_t EDGE_END = 0xbc;
static constexpr size_t UNDER_WATER = 0xbd;

/// Shadows lifted by more than this: indoors.
static constexpr float INDOORS = 0.5f;
/// The middle of a haze's start and end, in metres: up to the first it is a fog of the place's own, from the second on
/// the ordinary haze (the game's default goes from 50 to 700 m, so 375).
static constexpr float FOG_OF_A_PLACE = 250.0f;
static constexpr float ORDINARY_HAZE = 350.0f;
/// How much the thin haze hides of what is a kilometre away.
static constexpr float HIDDEN_KM = 0.64f;

/// How far a scene's haze is the ordinary one: by the middle of the two distances, which its thickness goes by.
///
/// @param block  The scene's block.
/// @return 1 for the ordinary one, 0 for a fog, for haze indoors or under water and for none; in between where one
///         turns into the other.
static float how_ordinary(const float block[WSMOD_SUN_BLOCK_FLOATS]) {
    const bool none = !(block[HAZE_END] > block[HAZE_START]);
    if (none || block[SHADOW_LIFT] > INDOORS || block[UNDER_WATER] > 0.0f) {
        return 0.0f;
    }
    const float middle = (block[HAZE_START] + block[HAZE_END]) * 0.5f;
    return fminf(fmaxf((middle - FOG_OF_A_PLACE) / (ORDINARY_HAZE - FOG_OF_A_PLACE), 0.0f), 1.0f);
}

/// Its thickness is 1 / the square of the middle of its two distances. Starting at the camera and complete at twice the
/// middle it hides 16/15 of 1 - 2^-(the square of the distance over the middle). The fade starts later and
/// later, until it starts where it ends and is none.
void wsmod_haze_thin(float block[WSMOD_SUN_BLOCK_FLOATS], const bool land) {
    const float ordinary = how_ordinary(block);
    if (ordinary <= 0.0f) {
        return;
    }
    if (land) {
        block[EDGE_START] += (block[EDGE_END] - block[EDGE_START]) * ordinary;
    }
    const float middle = (block[HAZE_START] + block[HAZE_END]) * 0.5f;
    const float games = 1.0f / (middle * middle);
    const float thin = fminf(-log2f(1.0f - HIDDEN_KM * 15.0f / 16.0f) / (1000.0f * 1000.0f), games);
    const float thickness = games + (thin - games) * ordinary;
    const float new_middle = 1.0f / sqrtf(thickness);
    const float games_end = block[HAZE_END] / middle;
    const float new_end = (games_end + (2.0f - games_end) * ordinary) * new_middle;
    block[HAZE_START] = 2.0f * new_middle - new_end;
    block[HAZE_END] = new_end;
}

/// As FUN_140262750 works them out.
WSModHazeThickness wsmod_haze_thickness(const float block[WSMOD_SUN_BLOCK_FLOATS]) {
    WSModHazeThickness thickness = {};
    const float start = block[HAZE_START];
    const float end = block[HAZE_END];
    if (!(end > start)) {
        return thickness;
    }
    const float middle = (start + end) * 0.5f;
    thickness.per_m2 = 1.0f / (middle * middle);
    thickness.full = 1.0f / (1.0f - exp2f(-end * end * thickness.per_m2));
    return thickness;
}
