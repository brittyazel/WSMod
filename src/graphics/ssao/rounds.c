// rounds - following the game's lighting rounds, draw by draw (see rounds.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "rounds.h"

#include <math.h>
#include <string.h>

/// Whether a round with this draw's target, viewport and depth lights the scene: a target at least
/// WSMOD_ROUND_MIN_TARGET each way, a viewport that covers it, and a depth buffer in t3.
///
/// @param draw  The round's deciding draw.
/// @return true if it does.
static bool lights_the_scene(const WSModRoundDraw* draw) {
    if (draw->target_width < WSMOD_ROUND_MIN_TARGET || draw->target_height < WSMOD_ROUND_MIN_TARGET) {
        return false;
    }
    // the viewport covers the target; the game offsets its viewports by half a pixel
    if (fabsf(draw->viewport_x) > 1.0f || fabsf(draw->viewport_y) > 1.0f ||
        fabsf(draw->viewport_width - (float)draw->target_width) > 1.0f ||
        fabsf(draw->viewport_height - (float)draw->target_height) > 1.0f) {
        return false;
    }
    return draw->depth_bound && draw->depth_is_buffer;
}

/// A draw that is not lighting ends the round in progress, unless it leaves the round's target alone; a lighting draw
/// on another target or through another viewport ends it and opens the next, and any lighting draw opens one. At the
/// round's first LightSunSkyPS draw it decides whether the round lights the scene; the scene round's first one that
/// reads the depth takes the camera.
WSModRoundSteps wsmod_round_step(WSModRound* round, const WSModRoundDraw* draw) {
    WSModRoundSteps steps = {};
    if (draw->shader.role == WSMOD_LIGHTING_NONE) {
        if (round->open && draw->leaves_target && draw->target == round->target) {
            return steps; // the lit image stays as it is
        }
        if (round->open) {
            steps.end = true;
            steps.ended = *round;
            memset(round, 0, sizeof *round);
        }
        return steps;
    }
    if (round->open && (draw->target != round->target || draw->viewport_width != round->viewport_width ||
        draw->viewport_height != round->viewport_height)) {
        steps.end = true; // straight into the next round, on another target or through another viewport
        steps.ended = *round;
        memset(round, 0, sizeof *round);
    }
    if (!round->open) {
        const WSModRound opened = {
                .open = true, .target = draw->target, .viewport_width = draw->viewport_width,
                .viewport_height = draw->viewport_height
            };
        *round = opened;
    }
    round->draws++;
    if (draw->shader.role == WSMOD_LIGHTING_FILL) {
        round->fill_draws++;
    }
    else if (draw->shader.role == WSMOD_LIGHTING_POINT) {
        round->point_draws++;
    }
    else if (draw->shader.variant >= 0 && draw->shader.variant < 128) {
        round->sun_variants[draw->shader.variant / 64] |= (uint64_t)1 << (draw->shader.variant % 64);
    }
    // decided at its first LightSunSkyPS draw, the first that reads the normals and the depth: what FillPS and LightPS
    // draws have bound can be left over from an earlier pass
    const bool sun = draw->shader.role == WSMOD_LIGHTING_SUN || draw->shader.role == WSMOD_LIGHTING_SUN_DEPTH;
    if (!round->decided && sun) {
        round->decided = true;
        round->scene = lights_the_scene(draw);
        round->deciding = *draw;
        steps.decide = true;
        steps.scene = round->scene;
    }
    // LightSunSkyPS variants that read the hardware depth carry the camera; the first of each scene round refreshes it
    if (round->decided && round->scene && !round->took_camera && draw->shader.role == WSMOD_LIGHTING_SUN_DEPTH) {
        round->took_camera = true;
        steps.take_camera = true;
    }
    return steps;
}

/// Marks the round in progress as having the occlusion in the G-buffer's alpha.
void wsmod_round_applied(WSModRound* round) {
    round->applied = true;
}

/// An even LightSunSkyPS variant (the ones that leave t2.w out) in a round whose occlusion is in the alpha.
bool wsmod_round_swaps(const WSModRound* round, const WSModLightingShader shader) {
    return round->applied && (shader.role == WSMOD_LIGHTING_SUN || shader.role == WSMOD_LIGHTING_SUN_DEPTH) &&
        shader.variant >= 0 && shader.variant < WSMOD_SUN_VARIANTS && shader.variant % 2 == 0;
}
