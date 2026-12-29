// far_camera.c - see far_camera.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_camera.h"

#include "../../platform/game/world.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/// The length of three floats.
///
/// @param vector  The three.
/// @return Their length.
static float length_of(const float vector[3]) {
    return sqrtf(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
}

/// The game's matrix goes column by column.
void wsmod_far_camera(const uint8_t* scene, WSModFarConstants* out) {
    float columns[4][4];
    float middle[3];
    float axes[4][4]; // the last is where the camera is
    memcpy(columns, scene + WSMOD_SCENE_TO_CLIP, sizeof columns);
    memcpy(middle, scene + WSMOD_SCENE_MIDDLE, sizeof middle);
    memcpy(axes, scene + WSMOD_SCENE_VIEW_AXES, sizeof axes);
    memcpy(out->middle, middle, sizeof middle);
    for (size_t row = 0; row < 4; row++) {
        double moved = columns[3][row]; // a place relative to the middle needs less exact numbers than one in the world
        for (size_t column = 0; column < 3; column++) {
            out->to_clip[row][column] = columns[column][row];
            moved += (double)columns[column][row] * (double)middle[column];
        }
        out->to_clip[row][3] = (float)moved;
    }
    for (size_t axis = 0; axis < 3; axis++) {
        out->eye[axis] = axes[3][axis] - middle[axis];
    }
    // the first two rows are the view's axes, stretched; the last is where it looks
    for (size_t axis = 0; axis < 2; axis++) {
        const float stretched = length_of(out->to_clip[axis]);
        out->view[axis] = 1.0f / stretched;
        for (size_t column = 0; column < 3; column++) {
            out->axes[axis][column] = out->to_clip[axis][column] / stretched;
        }
    }
    memcpy(out->axes[2], out->to_clip[3], 3 * sizeof(float));
    float projection[4][4];
    memcpy(projection, scene + WSMOD_SCENE_PROJECTION, sizeof projection);
    // the depth is (z * p22 + p32) / (z * p23), and z * p23 the meters along the view. From the projection alone:
    // to_clip is rounded differently for each way the camera looks, and worked out of that it was up to 3.5 m off at
    // 600 m
    out->view[2] = projection[2][2] * projection[2][3];
    out->view[3] = projection[3][2];
}
