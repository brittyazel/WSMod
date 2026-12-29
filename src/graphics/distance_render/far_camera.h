// far_camera - how the game's camera sees places given relative to the player
//
// Such places are small numbers wherever in the world the player is, and need no more exact ones than a float is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FAR_CAMERA_H
#define WSMOD_DISTANCE_RENDER_FAR_CAMERA_H

#include "../../platform/game/far_view.h"

#include <stdint.h>

/// Call, while a scene's view is drawn, to learn it.
///
/// @param scene  The scene.
/// @param out    Receives it: middle, eye, to_clip, axes, and view.
void wsmod_far_camera(const uint8_t* scene, WSModFarConstants* out);

#endif
