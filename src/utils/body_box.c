// body_box.c - the box turned into the world (see body_box.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "body_box.h"

#include <math.h>

/// The middle moved by the matrix; half the size on each of the world's axes is what each of the model's adds to it.
bool wsmod_body_box(const float min[3], const float max[3], const float matrix[4][4], const float margin_m,
                    float world_min[3], float world_max[3]) {
    for (int i = 0; i < 3; i++) {
        if (!(min[i] < max[i])) {
            // (not a number either; without end is found out below)
            return false;
        }
    }
    float middle[3];
    float half[3];
    for (int axis = 0; axis < 3; axis++) {
        middle[axis] = matrix[3][axis];
        half[axis] = margin_m;
        for (int i = 0; i < 3; i++) {
            middle[axis] += (min[i] + max[i]) * 0.5f * matrix[i][axis];
            half[axis] += (max[i] - min[i]) * 0.5f * fabsf(matrix[i][axis]);
        }
        if (!isfinite(middle[axis]) || !isfinite(half[axis])) {
            return false;
        }
    }
    for (int axis = 0; axis < 3; axis++) {
        world_min[axis] = middle[axis] - half[axis];
        world_max[axis] = middle[axis] + half[axis];
    }
    return true;
}
