// haze_hook - the haze of everything, changed as the game hands it to its shaders
//
// Hooks FUN_140262750 (build 16042), which writes a scene's haze into the constants of whatever has it, see-through
// things and particles too. It is given a copy of the scene's block with a thin haze (haze).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_HAZE_HOOK_H
#define WSMOD_DISTANCE_RENDER_HAZE_HOOK_H

#include "haze.h"

/// Call once, when the feature starts: checks the game's code and hooks it. Nothing changes before wsmod_haze_hook_set.
///
/// @return False if it is not the build this knows or cannot be hooked (logged).
[[nodiscard]] bool wsmod_haze_hook_install();

/// Call on the thread that renders, between frames.
///
/// @param thin  True for a thin haze from now on, false for the game's own.
/// @param land  There is land to be seen behind the view distance (wsmod_haze_thin).
void wsmod_haze_hook_set(bool thin, bool land);

#endif
