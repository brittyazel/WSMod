// shadow_zoom - how the shadow map is zoomed onto the ground within the shadows' reach, and how its lookup follows
// (see shadow_zoom.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_zoom.h"

#include <math.h>

#define MIN_SCALE 1.05f // below this the game's map is left as it is
#define MARGIN_FRACTION 0.1f // the area kept is the reach, plus this much of it, plus MARGIN_M: the camera moves in
#define MARGIN_M 3.0f // the frames between reading the rows back and using them
#define MIN_DEPTH_BIAS 2 // in steps of the 16-bit depth (about 1.8 cm each in game)
#define EDGE_FRACTION 0.9f // a reach further than the game's ends this far toward the nearest edge of its map's area
#define LONGER_STEP_M 2.0f // in steps of this, so it holds still while the map's area moves a little

/// The length of a three-component vector.
///
/// @param v  Its three components.
/// @return Its length.
static float length3(const float* v) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/// Works out the reach (no further than the game's map area goes), the scale that makes a circle of that reach, with a
/// margin, fill the map (at most `max_scale`), and the offset that puts the camera's place in the map's middle; and
/// the fade when the reach is not the game's (see shadow_zoom.h).
bool wsmod_shadow_zoom_make(const float rows[4][4], const float distance_m, const float max_scale,
                            WSModShadowZoom* zoom, float* reach_m) {
    // uv a metre at most, in any direction: what a sphere of the reach around the camera spans in the map
    const float per_metre = fmaxf(length3(rows[0]), length3(rows[1]));
    const float game_reach = rows[3][3] > 0 ? 1.0f / sqrtf(rows[3][3]) : 0.0f;
    const float u = rows[0][3]; // the camera's place in the map
    const float v = rows[1][3];
    if (!(game_reach > 0) || !isfinite(game_reach)) {
        return false; // nothing usable read back
    }
    float reach = distance_m > 0 ? distance_m : game_reach;
    if (reach > game_reach && per_metre > 0) {
        // further than the game: only as far as its map's area goes (it draws no shadow casters beyond it), toward
        // the nearest edge, with the rows' own length (shorter than the ground's span: the safe side)
        const float to_edge = fminf(fminf(u, 1 - u), fminf(v, 1 - v)) / per_metre;
        const float longest = floorf(EDGE_FRACTION * to_edge / LONGER_STEP_M) * LONGER_STEP_M;
        reach = fminf(reach, fmaxf(game_reach, longest));
    }
    const bool changed = fabsf(reach - game_reach) > 0.01f;
    if (reach_m) {
        *reach_m = reach;
    }
    if (!(per_metre > 0) || !(reach > 0) || !isfinite(per_metre) || !isfinite(reach)) {
        return false;
    }
    const float radius = reach * (1 + MARGIN_FRACTION) + MARGIN_M;
    float scale = 1.0f / (2 * radius * per_metre);
    scale = scale > max_scale ? max_scale : scale;
    scale = scale < MIN_SCALE ? 1.0f : scale;
    const float fade = changed ? 1.0f / (reach * reach) : 0.0f; // the game fades out by 1 / sqrt(w)
    if (scale == 1.0f && fade == 0) {
        return false;
    }
    if (scale == 1.0f) {
        // no zoom: the game's own placement, which puts more of its map ahead of the camera than behind
        const WSModShadowZoom unzoomed = {.scale = 1.0f, .fade = fade};
        *zoom = unzoomed;
        return true;
    }
    const WSModShadowZoom zoomed = {
            .scale = scale, .offset_u = 0.5f - scale * u, .offset_v = 0.5f - scale * v, .fade = fade,
        };
    *zoom = zoomed;
    return true;
}

/// The game's viewport scaled by the zoom and moved by its offset, in texels.
WSModShadowViewport wsmod_shadow_zoom_viewport(const WSModShadowZoom* zoom, const float map_size,
                                               const WSModShadowViewport game) {
    // texel t becomes scale * t + offset * size, the lookup's change in texels: with the game's pixel p = t + its
    // top-left, the new top-left is offset * size + the game's
    const WSModShadowViewport viewport = {
            .x = zoom->offset_u * map_size + game.x, .y = zoom->offset_v * map_size + game.y,
            .width = game.width * zoom->scale, .height = game.height * zoom->scale,
        };
    return viewport;
}

/// The game's bias divided by the scale, rounded, and never below MIN_DEPTH_BIAS (nor changed when it is already
/// that small or there is no zoom).
int wsmod_shadow_zoom_depth_bias(const int game_bias, const float scale) {
    if (game_bias <= MIN_DEPTH_BIAS || !(scale > 1)) {
        return game_bias;
    }
    const int bias = (int)lroundf((float)game_bias / scale);
    return bias < MIN_DEPTH_BIAS ? MIN_DEPTH_BIAS : bias;
}
