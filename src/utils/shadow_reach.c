// shadow_reach.c - a box moved along a line against a frustum (see shadow_reach.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_reach.h"

#include <math.h>

/// Added to the distance shadows show to, in metres: it is the last frame's, and it changes with the camera.
static constexpr float DISTANCE_MARGIN = 5.0f;
/// A plane is a side of a view along the light if the light runs along it to within this (the sine of the angle).
static constexpr float ALONG = 0.05f;

/// For each plane: the box's corner farthest inside, where the box starts and where it ends.
bool wsmod_shadow_reach_in_view(const float planes[6][4], const float min[3], const float max[3],
                                const float direction[3], const float length) {
    for (int i = 0; i < 6; i++) {
        const float* plane = planes[i];
        float start = plane[3];
        float slope = 0.0f;
        for (int axis = 0; axis < 3; axis++) {
            const float innermost = plane[axis] > 0.0f ? min[axis] : max[axis];
            start += plane[axis] * innermost;
            slope += plane[axis] * direction[axis];
        }
        // moving inwards only helps with a length (0 * INFINITY is not a number)
        const bool enters = slope < 0.0f && length > 0.0f && start + slope * length <= 0.0f;
        if (start > 0.0f && !enters) {
            return false;
        }
    }
    return true;
}

/// Whether a box, moved along the light, comes near enough to the camera: the ball around the box, at the point of its
/// way nearest the camera.
///
/// @param camera    What the shadows are drawn for.
/// @param min       The box's smallest corner.
/// @param max       Its largest corner.
/// @param distance  How near that is, in metres.
/// @param length    How far the box moves; INFINITY for no end.
/// @return False if it stays farther away.
static bool comes_near(const WSModShadowCamera* camera, const float min[3], const float max[3], const float distance,
                       const float length) {
    float to_eye[3];
    float along = 0.0f;
    float radius_squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        const float middle = (min[axis] + max[axis]) * 0.5f;
        const float half = (max[axis] - min[axis]) * 0.5f;
        to_eye[axis] = camera->eye[axis] - middle;
        along += to_eye[axis] * camera->from_sun[axis];
        radius_squared += half * half;
    }
    along = fminf(fmaxf(along, 0.0f), length); // the light only goes on from it
    float squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        const float gap = to_eye[axis] - along * camera->from_sun[axis];
        squared += gap * gap;
    }
    const float nearest = sqrtf(squared) - sqrtf(radius_squared);
    return !(nearest > distance + DISTANCE_MARGIN); // (not a number: it may)
}

/// Whether the shadow of a box may show in the air: its way ends where all of it is lower than that.
///
/// @param camera  What the shadows are drawn for.
/// @param min     The box's smallest corner.
/// @param max     Its largest corner.
/// @return False only if it cannot.
static bool shows_in_the_air(const WSModShadowCamera* camera, const float min[3], const float max[3]) {
    if (!(camera->air_distance_m > 0.0f) || max[1] < camera->air_above) {
        return false;
    }
    const float length = (max[1] - camera->air_above) / -camera->from_sun[1];
    return comes_near(camera, min, max, camera->air_distance_m, length) &&
        wsmod_shadow_reach_in_view(camera->planes, min, max, camera->from_sun, length);
}

/// Grows the box, then moves it along the light: without end for the ground, which can be any way down.
bool wsmod_shadow_reach_may_show(const WSModShadowCamera* camera, const float min[3], const float max[3]) {
    float grown_min[3];
    float grown_max[3];
    for (int axis = 0; axis < 3; axis++) {
        const bool is_box = isfinite(min[axis]) && isfinite(max[axis]) && min[axis] < max[axis];
        if (!is_box) {
            return true;
        }
        grown_min[axis] = min[axis] - WSMOD_SHADOW_REACH_MARGIN_M;
        grown_max[axis] = max[axis] + WSMOD_SHADOW_REACH_MARGIN_M;
    }
    if (camera->distance_m > 0.0f && !comes_near(camera, grown_min, grown_max, camera->distance_m, INFINITY)) {
        return shows_in_the_air(camera, grown_min, grown_max);
    }
    return wsmod_shadow_reach_in_view(camera->planes, grown_min, grown_max, camera->from_sun, INFINITY);
}

/// A side's distance made the one at which the point is `reach` inside it, if that is further in.
void wsmod_shadow_reach_narrow(float planes[6][4], const float at[3], const float direction[3], const float reach) {
    for (int i = 0; i < 6; i++) {
        float* plane = planes[i];
        const float slope = plane[0] * direction[0] + plane[1] * direction[1] + plane[2] * direction[2];
        if (!(fabsf(slope) < ALONG)) {
            continue; // across the light: how far up and down it the view reaches
        }
        const float nearer = -(plane[0] * at[0] + plane[1] * at[1] + plane[2] * at[2]) - reach;
        if (nearer > plane[3]) {
            plane[3] = nearer;
        }
    }
}
