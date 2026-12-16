// shadow_zoom - how the shadow map is zoomed onto the ground within the shadows' reach, and how its lookup follows
// (see shadow_zoom.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_zoom.h"

#include <math.h>

#define MAX_SCALE 4.0f // a viewport may be at most 16384 wide: 4 times a 4096 map
#define MIN_SCALE 1.05f // below this the game's map is left as it is
#define MARGIN_FRACTION 0.1f // the area kept is the reach, plus this much of it, plus MARGIN_M: the camera moves in
#define MARGIN_M 3.0f // the frames between reading the rows back and using them
#define CAMERA_FACTOR 1.4f // the reach is at least this times the camera's distance: the fade is gentle there
#define REACH_STEP_M 2.0f // the reach for the camera moves in these steps
#define MIN_DEPTH_BIAS 2 // in steps of the 16-bit depth (about 1.8 cm each in game)

static float length3(const float* v) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

bool wsmod_shadow_zoom_make(const float rows[4][4], const float distance_m, WSModShadowZoom* zoom, float* reach_m,
                            float* game_reach_m) {
    // uv a metre at most, in any direction: what a sphere of the reach around the camera spans in the map
    const float per_metre = fmaxf(length3(rows[0]), length3(rows[1]));
    const float game_reach = rows[3][3] > 0 ? 1.0f / sqrtf(rows[3][3]) : 0.0f;
    const bool shorter = distance_m > 0 && distance_m < game_reach;
    const float reach = shorter ? distance_m : game_reach;
    if (game_reach_m) {
        *game_reach_m = game_reach;
    }
    if (reach_m) {
        *reach_m = reach;
    }
    if (!(per_metre > 0) || !(reach > 0) || !isfinite(per_metre) || !isfinite(reach)) {
        return false;
    }
    const float radius = reach * (1 + MARGIN_FRACTION) + MARGIN_M;
    float scale = 1.0f / (2 * radius * per_metre);
    scale = scale > MAX_SCALE ? MAX_SCALE : scale < MIN_SCALE ? 1.0f : scale;
    const float fade = shorter ? 1.0f / (distance_m * distance_m) : 0.0f; // the game fades out by 1 / sqrt(w)
    if (scale == 1.0f && fade == 0) {
        return false;
    }
    const float u = rows[0][3]; // the camera's place in the map
    const float v = rows[1][3];
    *zoom = (WSModShadowZoom){.scale = scale, .offset_u = 0.5f - scale * u, .offset_v = 0.5f - scale * v, .fade = fade};
    return true;
}

WSModShadowViewport wsmod_shadow_zoom_viewport(const WSModShadowZoom* zoom, const float map_size,
                                               const WSModShadowViewport game) {
    // texel t becomes scale * t + offset * size, the lookup's change in texels: with the game's pixel p = t + its
    // top-left, the new top-left is offset * size + the game's
    return (WSModShadowViewport){
            .x = zoom->offset_u * map_size + game.x, .y = zoom->offset_v * map_size + game.y,
            .width = game.width * zoom->scale, .height = game.height * zoom->scale,
        };
}

float wsmod_shadow_zoom_ground_span(const float row[4], const float depth_row[4]) {
    float along[3] = {row[0], row[1], row[2]};
    const float up_length = length3(depth_row);
    if (up_length > 0 && isfinite(up_length)) {
        const float dot = (row[0] * depth_row[0] + row[1] * depth_row[1] + row[2] * depth_row[2]) /
            (up_length * up_length);
        for (int i = 0; i < 3; i++) {
            along[i] -= dot * depth_row[i];
        }
    }
    const float per_metre = length3(along);
    return per_metre > 0 && isfinite(per_metre) ? 1.0f / per_metre : 0.0f;
}

float wsmod_shadow_zoom_nearest(const float* distances, const size_t count) {
    float nearest = 0;
    for (size_t i = 0; i < count; i++) {
        if (distances[i] > 0 && isfinite(distances[i]) && (nearest == 0 || distances[i] < nearest)) {
            nearest = distances[i];
        }
    }
    return nearest;
}

float wsmod_shadow_zoom_reach(const float setting_m, const float camera_m, const float current_m) {
    if (!(setting_m > 0)) {
        return 0;
    }
    const float for_camera = camera_m > 0 && isfinite(camera_m) ? CAMERA_FACTOR * camera_m : 0;
    const float wanted = for_camera > setting_m ? for_camera : setting_m;
    if (current_m > 0 && isfinite(current_m) && wanted <= current_m && wanted > current_m - REACH_STEP_M) {
        return current_m; // within a step of what it is: kept
    }
    const float stepped = ceilf(for_camera / REACH_STEP_M) * REACH_STEP_M;
    return stepped > setting_m ? stepped : setting_m;
}

int wsmod_shadow_zoom_depth_bias(const int game_bias, const float scale) {
    if (game_bias <= MIN_DEPTH_BIAS || !(scale > 1)) {
        return game_bias;
    }
    const int bias = (int)lroundf((float)game_bias / scale);
    return bias < MIN_DEPTH_BIAS ? MIN_DEPTH_BIAS : bias;
}
