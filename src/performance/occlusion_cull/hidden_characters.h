// hidden_characters - leaves out of the camera's view the characters hidden behind nearer things (hide_characters)
//
// The game lists characters apart from props and asks only whether they are in the camera's view, so everyone behind
// a wall is drawn, with what they wear and hold and their effects. Once the camera's list is built (game/scene_view),
// each character whose box the depth map (occlusion_map) says is hidden is taken off it, as one outside the view. The
// shadow map keeps its own list, so its shadow stays; and it is marked as drawn all the same, for what asks that (as
// the props are: an overhead icon shows only over what was drawn). The file wsmod\hide_characters_off turns it off
// while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_HIDDEN_CHARACTERS_H
#define WSMOD_OCCLUSION_CULL_HIDDEN_CHARACTERS_H

#include "occlusion_map.h"

#include <stdint.h>

/// Call once, from the feature's apply, to set up its off switch.
void wsmod_hidden_characters_init();

/// Call on the main thread before each render of the world for the camera: looks at the switch.
///
/// @param culling  Whether what is hidden is left out this frame (false: only counted).
void wsmod_hidden_characters_frame(bool culling);

/// Call once the camera's list of characters is built, on the thread that built it.
///
/// @param scene  The scene.
/// @param map    The depth map for this frame's camera.
/// @param frame  The scene's frame number.
void wsmod_hidden_characters_leave_out(uint8_t* scene, const WSModOcclusionMap* map, int32_t frame);

/// Call on the main thread to log the counts since the last call, and start again.
void wsmod_hidden_characters_log();

#endif
