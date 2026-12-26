// arrival_hook - has things come up by time as they come into reach (object_arrival)
//
// FUN_1403640d0 (build 16042) lists the things in a view with how solid each is. Where it has worked that out, this
// takes it times how far the thing has come up. Only for the camera's own view of the world, not for its shadow map.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_ARRIVAL_HOOK_H
#define WSMOD_DISTANCE_RENDER_ARRIVAL_HOOK_H

#include <stdint.h>

/// Call once, when the feature starts: checks the game's code and hooks it. Nothing changes before
/// wsmod_arrival_hook_frame.
///
/// @return False if it is not the build this knows or cannot be hooked (logged): things come up at once.
[[nodiscard]] bool wsmod_arrival_hook_install();

/// Call at the end of each frame, on the thread that renders.
///
/// @param scene  The world's scene; nullptr to have things come up as the game has it.
void wsmod_arrival_hook_frame(const uint8_t* scene);

#endif
