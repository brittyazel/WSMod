// render_stage - the steps of the main pass, shared by the features that do something between two of them
//
// The game draws the world's picture in FUN_14035ff70, in stages (build 16042): before each it tells the renderer's
// helper (PTR_140c65688) which comes next, through FUN_14025a310. This module owns the single hook on that, so features
// can act at a known point of the frame without hooking it twice or guessing it from what is drawn. A step is told by
// where the call returns to, so the same function's calls for other pictures (portraits) are not taken for it. The
// hook is installed only if the function and the calls told apart are those of this build.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_RENDER_STAGE_H
#define WSMOD_GAME_RENDER_STAGE_H

/// The steps features act at.
typedef enum {
    /// The opaque world is in the G-buffer; next are the sky, the far land, the lights, and what is see-through.
    WSMOD_STAGE_SOLID_DRAWN,
    /// The opaque world is lit and all its haze is over it: that of each area with a light of its own, then the
    /// outdoors'. Next are the plants.
    WSMOD_STAGE_HAZE_LAID,
    WSMOD_STAGE_STEPS
} WSModStageStep;

/// Runs at a step, before the game's function, on the thread that renders.
typedef void WSModStageReached();

/// Call from a feature's apply to be told at a step. The first call installs the hook.
///
/// @param step     The step.
/// @param reached  The function to run.
/// @return False if the game's code is not known, the hook cannot be installed, or there are too many functions. The
///         reason is in the log; the game is untouched.
[[nodiscard]] bool wsmod_render_stage_watch(WSModStageStep step, WSModStageReached* reached);

#endif
