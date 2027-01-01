// zoom_steps.c - the wheel's steps and the glide between them (see zoom_steps.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "zoom_steps.h"

#include <math.h>

static constexpr float STEP = 1.25f; ///< How many times larger one notch of the wheel makes the map.
static constexpr float GLIDE_MS = 60.0f; ///< In this time about two thirds of the way are gone.
static constexpr float NEAR_ENOUGH = 0.002f; ///< This part of the size off is taken as there: a few pixels.

/// Takes the smaller of what fits in width and in height.
float wsmod_zoom_whole(const float window_width, const float window_height, const float map_width,
                       const float map_height) {
    if (window_width <= 0.0f || window_height <= 0.0f || map_width <= 0.0f || map_height <= 0.0f) {
        return 1.0f;
    }
    const float fits = fminf(window_width / map_width, window_height / map_height);
    return fminf(fits, 1.0f);
}

/// Multiplies by the step for each notch, and stops at the ends.
float wsmod_zoom_step(const float zoom, const float notches, const float whole) {
    const float next = zoom * powf(STEP, notches);
    if (notches >= 0.0f) {
        return fminf(next, WSMOD_MAP_ZOOM_CLOSEST);
    }
    // what would be left to the end is no step of its own if it hardly shows
    const float shown_as_whole = whole * sqrtf(sqrtf(STEP));
    return next < shown_as_whole ? whole : next;
}

/// Goes a part of the way by the time, on a scale where each doubling is as far as the last.
float wsmod_zoom_glide(const float zoom, const float target, const float ms) {
    const float part = 1.0f - expf(-fmaxf(ms, 0.0f) / GLIDE_MS);
    const float next = zoom * powf(target / zoom, part);
    return fabsf(next / target - 1.0f) < NEAR_ENOUGH ? target : next;
}
