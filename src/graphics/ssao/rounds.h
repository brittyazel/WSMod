// rounds - following the game's lighting rounds, draw by draw
//
// A round is the game's lighting draws (FillPS, LightSunSkyPS, LightPS) on one target through one viewport; it
// ends at the first draw that is not lighting, or at a lighting draw on another target or through another viewport.
// Only some rounds light the scene, and only those get the occlusion. What was learnt in the game, each a case in
// tests/graphics/ssao/test_rounds.c:
// - a round is decided at its first LightSunSkyPS draw, the first that reads the normals (t2) and the depth (t3).
//   FillPS reads no textures, and what its draws have bound is whatever was left: nothing at first, the water's
//   linear depth and normals in some views (which made whole scene rounds look like the water's). LightPS does not
//   apply the game's ambient occlusion, so a round of FillPS and LightPS alone needs no deciding;
// - the character portraits (52x52 and 64x64) are lit on the scene's own full-size targets through a small viewport,
//   one straight before the scene's lighting with no other draw between: a round lights the scene only if its
//   viewport covers the target, and a change of viewport ends a round;
// - the game offsets its viewports by half a pixel, so the viewport is compared with a pixel's tolerance;
// - the water is lit from a linear depth of its own (not a depth buffer): such a round does not light the scene;
// - targets smaller than 256 pixels across are never the scene;
// - the scene's rounds are split in two by a draw in the middle; each half is a round of its own. But a draw that
//   cannot change the lit image (the game marks the stencil for its light volumes with such) does not end a round:
//   ending one costs several passes over the whole screen.
// Pure logic, so it is tested on the host; ssao.c gathers the facts about each draw and does what this says.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SSAO_ROUNDS_H
#define WSMOD_SSAO_ROUNDS_H

#include "lighting_shaders.h"

#include <stdint.h>

/// A lit-image target smaller than this, in either direction, is never the scene.
#define WSMOD_ROUND_MIN_TARGET 256

/// What ssao.c knows about one of the game's draws.
typedef struct {
    WSModLightingShader shader; // role WSMOD_LIGHTING_NONE for a draw that is not lighting; only the next two are read
                                // then
    bool leaves_target; // it cannot change its render target's colour (no pixel shader, or the colour not written)
    uintptr_t target; // the first render target, as an identity only (0: none)
    unsigned target_width; // its size
    unsigned target_height;
    float viewport_x; // the first viewport
    float viewport_y;
    float viewport_width;
    float viewport_height;
    bool depth_bound; // the pixel shader has a texture in slot 3
    bool depth_is_buffer; // and it is a depth-stencil texture
    uintptr_t normals; // the view in slot 2 (the G-buffer's normals), as an identity only, for the trace
} WSModRoundDraw;

/// The round in progress. Zeroed: no round.
typedef struct {
    bool open;
    bool decided; // whether the round lights the scene was worked out
    bool scene; // it does (meaningful once decided)
    bool took_camera; // the camera was taken from one of its draws
    bool applied; // the occlusion went into the G-buffer's alpha (the caller says so: wsmod_round_applied)
    unsigned draws; // its draws so far
    unsigned fill_draws; // of them FillPS, LightPS
    unsigned point_draws;
    uint64_t sun_variants[2]; // the LightSunSkyPS variants it drew, a bit each (for the trace)
    WSModRoundDraw deciding; // the draw that decided it (meaningful once decided), for the trace
    uintptr_t target;
    float viewport_width;
    float viewport_height;
} WSModRound;

/// What to do around one draw, in this order.
typedef struct {
    bool end; // end the round that was in progress (its state is the one before this call: see `ended`)
    WSModRound ended; // with `end`: that round, to put its alpha back if it was applied
    bool decide; // this draw decides the round now in progress: if `scene`, apply the occlusion now (before the draw,
    // which is the round's first sky light)
    bool scene;
    bool take_camera; // take the camera constants and views from this draw
} WSModRoundSteps;

/// Follows one of the game's draws.
///
/// @param round  The round in progress, updated.
/// @param draw   The draw.
/// @return What to do before the draw.
[[nodiscard]] WSModRoundSteps wsmod_round_step(WSModRound* round, const WSModRoundDraw* draw);

/// Records that the occlusion went into the G-buffer's alpha for the round in progress.
///
/// @param round  The round in progress.
void wsmod_round_applied(WSModRound* round);

/// Whether a draw of this shader is to be drawn with its odd LightSunSkyPS partner, which applies the occlusion:
/// an even LightSunSkyPS variant, while the round's occlusion is in the alpha.
///
/// @param round   The round in progress.
/// @param shader  The lighting shader the draw binds.
/// @return true to draw with the partner.
[[nodiscard]] bool wsmod_round_swaps(const WSModRound* round, WSModLightingShader shader);

#endif
