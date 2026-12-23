// reuse_rule.c - the rule (see reuse_rule.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "reuse_rule.h"

#include <math.h>

/// How much two projections' scales may differ and still be the same field of view.
static constexpr float SAME_SCALE = 1e-4f;
static constexpr float DEGREES_PER_RADIAN = 57.29578f;
/// How far too_old goes up: half a second at 40 frames a second, so a hitch or two does not count as slow.
static constexpr unsigned SLOW_AFTER = 20;

/// Whether the camera is close enough to the one the map was drawn for. Written so that a value that is not a number
/// makes it not close.
///
/// @param drawn  The camera the map was drawn for.
/// @param now    This frame's.
/// @return True if it turned and moved little, and its field of view is the same.
static bool camera_close(const WSModShadowReuseCamera* drawn, const WSModShadowReuseCamera* now) {
    float across_squared = 0.0f; // of the line between the two axes' ends
    float moved_squared = 0.0f;
    float length_squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        const float turned = now->along[axis] - drawn->along[axis];
        const float moved = now->eye[axis] - drawn->eye[axis];
        across_squared += turned * turned;
        moved_squared += moved * moved;
        length_squared += now->along[axis] * now->along[axis];
    }
    // the ends of two unit vectors an angle apart are 2 sin(angle / 2) apart
    const float most_across = 2.0f * sinf(WSMOD_SHADOW_REUSE_MAX_TURN_DEGREES / DEGREES_PER_RADIAN * 0.5f);
    const bool is_axis = fabsf(length_squared - 1.0f) < 0.01f;
    const bool same_view = fabsf(now->projection[0] - drawn->projection[0]) <= SAME_SCALE &&
        fabsf(now->projection[1] - drawn->projection[1]) <= SAME_SCALE;
    return is_axis && same_view && across_squared <= most_across * most_across &&
        moved_squared <= WSMOD_SHADOW_REUSE_MAX_MOVE_M * WSMOD_SHADOW_REUSE_MAX_MOVE_M;
}

/// Counts a frame that could have used the last map again, but for its age.
///
/// @param reuse    What is remembered.
/// @param too_old  Whether it was too old.
static void count_age(WSModShadowReuse* reuse, const bool too_old) {
    if (too_old) {
        reuse->too_old += reuse->too_old < SLOW_AFTER ? 1 : 0;
        reuse->slow = reuse->slow || reuse->too_old == SLOW_AFTER;
        return;
    }
    reuse->too_old -= reuse->too_old > 0 ? 1 : 0;
    reuse->slow = reuse->slow && reuse->too_old > 0;
}

/// Uses the last map again once, if it is there, new enough and drawn for nearly this camera; else notes this frame's.
WSModShadowReuseAnswer wsmod_reuse_rule_step(WSModShadowReuse* reuse, const WSModShadowReuseCamera* camera,
                                               const double now_ms, const bool kept,
                                               const WSModShadowReuseWish wish) {
    WSModShadowReuseAnswer answer = WSMOD_SHADOW_REUSED;
    const double age_ms = now_ms - reuse->drawn_ms;
    if (!kept || !reuse->drawn || reuse->reused) {
        answer = WSMOD_SHADOW_DRAWN_IN_TURN;
    }
    else {
        const bool too_old = !(age_ms >= 0.0 && age_ms <= WSMOD_SHADOW_REUSE_MAX_AGE_MS);
        const bool close = camera_close(&reuse->camera, camera);
        count_age(reuse, too_old);
        if (too_old || !close) {
            const bool granted = wish == WSMOD_SHADOW_REUSE_NEEDED || (wish == WSMOD_SHADOW_REUSE_WANTED && close);
            answer = granted ? WSMOD_SHADOW_REUSED_AS_WISHED
                             : too_old ? WSMOD_SHADOW_DRAWN_TOO_OLD : WSMOD_SHADOW_DRAWN_CAMERA;
        }
    }
    if (answer == WSMOD_SHADOW_REUSED || answer == WSMOD_SHADOW_REUSED_AS_WISHED) {
        reuse->reused = true;
        return answer;
    }
    reuse->drawn = true;
    reuse->reused = false;
    reuse->drawn_ms = now_ms;
    reuse->camera = *camera;
    return answer;
}
