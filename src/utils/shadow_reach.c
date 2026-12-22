// shadow_reach.c - a box moved along a line against a frustum (see shadow_reach.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_reach.h"

#include <math.h>

/// Added to an object's box on every side, in metres.
static constexpr float BOX_MARGIN = 1.0f;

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

/// Grows the box, then moves it along the light without end.
bool wsmod_shadow_reach_may_show(const float planes[6][4], const float min[3], const float max[3],
                                 const float from_sun[3]) {
    float grown_min[3];
    float grown_max[3];
    for (int axis = 0; axis < 3; axis++) {
        const bool is_box = isfinite(min[axis]) && isfinite(max[axis]) && min[axis] < max[axis];
        if (!is_box) {
            return true;
        }
        grown_min[axis] = min[axis] - BOX_MARGIN;
        grown_max[axis] = max[axis] + BOX_MARGIN;
    }
    return wsmod_shadow_reach_in_view(planes, grown_min, grown_max, from_sun, INFINITY);
}
