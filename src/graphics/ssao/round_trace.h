// round_trace - the log of the game's lighting rounds and what came of each (debug_ao_trace)
//
// Logs each kind of round the first time it is seen, how many there were of each kind every two seconds, and the rounds
// that light the scene but went without the occlusion. On the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ROUND_TRACE_H
#define WSMOD_ROUND_TRACE_H

#include "rounds.h"

/// What came of a round.
typedef enum {
    WSMOD_ROUND_NOT_SCENE = 0, ///< Not a round that lights the scene.
    WSMOD_ROUND_APPLIED, ///< The occlusion went into the G-buffer's alpha.
    WSMOD_ROUND_NOT_READY, ///< Our textures could not be made.
    WSMOD_ROUND_NO_FIT, ///< No camera yet, or the depth and normal views are not the target's size.
    WSMOD_ROUND_NO_NORMAL_TARGET, ///< The G-buffer's normal texture cannot be written.
} WSModRoundOutcome;

/// Call when a round ends.
///
/// @param ended          The round.
/// @param outcome        What came of it.
/// @param views_match    Whether its deciding draw read the views the occlusion is worked out from.
/// @param scene_normals  The view of the scene's normals, as an identity only.
void wsmod_round_trace(const WSModRound* ended, WSModRoundOutcome outcome, bool views_match,
                       uintptr_t scene_normals);

#endif
