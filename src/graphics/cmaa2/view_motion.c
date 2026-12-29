// view_motion.c - see view_motion.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "view_motion.h"

#include "../../platform/game/world.h"

#include <math.h>
#include <string.h>

/// Nobody travels so far in a frame, in meters: that is a jump to another place.
static constexpr float JUMP_M = 25.0f;

/// The matrix without where the camera is: that is a large number, and what is left of two of them rounded.
WSModSeen wsmod_seen_from(const uint8_t* scene) {
    float columns[4][4]; // the game's: the numbers for a place come one after the other
    float projection[4][4];
    WSModSeen seen;
    memcpy(columns, scene + WSMOD_SCENE_TO_CLIP, sizeof columns);
    memcpy(projection, scene + WSMOD_SCENE_PROJECTION, sizeof projection);
    memcpy(seen.eye, scene + WSMOD_SCENE_VIEW_AXES + 3 * sizeof columns[0], sizeof seen.eye);
    static const size_t ROWS[3] = {0, 1, 3};
    for (size_t i = 0; i < 3; i++) {
        for (size_t axis = 0; axis < 3; axis++) {
            seen.to_clip[i][axis] = columns[axis][ROWS[i]];
        }
    }
    seen.depth[0] = projection[2][2] * projection[2][3];
    seen.depth[1] = projection[3][2];
    return seen;
}

/// Two directions along each other.
///
/// @param first   One.
/// @param second  The other.
/// @return Their product.
static float dot(const float first[3], const float second[3]) {
    return first[0] * second[0] + first[1] * second[1] + first[2] * second[2];
}

/// What is seen at x, y is, for each meter along the view, forward, x across, and y up from the camera; then on by how
/// far the camera moved, and through the last frame's matrix.
bool wsmod_view_motion(const WSModSeen* now, const WSModSeen* before, float rows[3][4]) {
    float ways[3][3]; // across, up, and forward, for a meter along the view
    for (size_t i = 0; i < 3; i++) {
        const float squared = dot(now->to_clip[i], now->to_clip[i]);
        if (!(squared > 1e-6f) || !isfinite(squared)) {
            return false;
        }
        for (size_t axis = 0; axis < 3; axis++) {
            ways[i][axis] = now->to_clip[i][axis] / squared; // the three stand at right angles to each other
        }
    }
    float moved[3];
    for (size_t axis = 0; axis < 3; axis++) {
        moved[axis] = now->eye[axis] - before->eye[axis];
    }
    if (!(dot(moved, moved) < JUMP_M * JUMP_M)) {
        return false;
    }
    for (size_t row = 0; row < 3; row++) {
        for (size_t i = 0; i < 3; i++) {
            rows[row][i] = dot(before->to_clip[row], ways[i]);
        }
        rows[row][3] = dot(before->to_clip[row], moved);
    }
    return true;
}
