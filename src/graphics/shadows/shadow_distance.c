// shadow_distance.c - the distance, by the map's sides (see shadow_distance.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_distance.h"

#include <math.h>

static constexpr float STEP_M = 2.0f;
/// How much of the way to the map's nearest side is used: the camera moves on before the map is drawn again.
static constexpr float OF_THE_WAY = 0.9f;

static float g_wanted_m;
static float g_distance_m;

/// The camera's place in clip space against the four sides at 1 and -1, and the most a metre spans there.
float wsmod_shadow_distance_in(const float to_clip[4][4], const float eye[3], const float wanted_m) {
    float to_side = INFINITY; // in clip space, of the nearest
    float per_metre = 0.0f;
    for (int axis = 0; axis < 2; axis++) {
        const float x = to_clip[0][axis];
        const float y = to_clip[1][axis];
        const float z = to_clip[2][axis];
        const float at = eye[0] * x + eye[1] * y + eye[2] * z + to_clip[3][axis];
        to_side = fminf(to_side, 1.0f - fabsf(at));
        per_metre = fmaxf(per_metre, sqrtf(x * x + y * y + z * z));
    }
    const bool no_perspective = to_clip[0][3] == 0.0f && to_clip[1][3] == 0.0f && to_clip[2][3] == 0.0f;
    if (!no_perspective || !(per_metre > 0.0f) || !isfinite(to_side / per_metre)) {
        return 0.0f;
    }
    const float covered_m = floorf(OF_THE_WAY * to_side / per_metre / STEP_M) * STEP_M;
    return fmaxf(fminf(wanted_m, covered_m), WSMOD_SHADOW_DISTANCE_GAME_M);
}

/// Keeps it.
void wsmod_shadow_distance_want(const float wanted_m) {
    g_wanted_m = wanted_m;
}

/// For the distance wanted.
void wsmod_shadow_distance_map_drawn(const float to_clip[4][4], const float eye[3]) {
    g_distance_m = wsmod_shadow_distance_in(to_clip, eye, g_wanted_m);
}

/// As worked out last.
float wsmod_shadow_distance() {
    return g_distance_m;
}
