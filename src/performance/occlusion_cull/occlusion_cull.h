// occlusion_cull - finding the props and terrain tiles in view that are hidden behind nearer things
//
// The game culls what it draws only by the camera's view (the frustum) and by size on screen: a building behind a
// wall is drawn. Every prop and terrain tile of the main camera's view goes through one test, FUN_14035bdf0 (is this
// box in the scene's view?), so an answer "no" there for a hidden box would give it exactly the state of one outside
// the view, which the rest of the game already handles (its shadow, for one, comes from the shadow map's own list).
//
// This stage only COUNTS: it answers what the game answers, and logs every 10 seconds how many of the boxes the game
// found in view an earlier frame's depth says are hidden. How it decides (occlusion_map.h, depth_readback.h):
// - FUN_14035fc90, the main camera's render of the world's scene, is hooked. On the way in, the scene's camera matrix
//   is found (the one whose frustum is the planes the game culls with) and the newest depth grid read back is turned
//   into a map for it; on the way out, this frame's depth buffer (the largest bound while it ran with a colour target
//   of its own size, so never the shadow map) is shrunk and sent back for a later frame.
// - FUN_14035bdf0 is hooked, through a wrapper that keeps every register the game's own function keeps (the prop
//   list's loop holds values in r9-r11 across the call). Only while the main camera renders the world's scene, and
//   only for its calls from the prop list (FUN_1403640d0) and the terrain tiles (FUN_1403613f0), is a box the game
//   keeps tested against the map. The shadow map (the same scene, from the light: FUN_140361040) is never tested.
// Off by default: in development.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_H
#define WSMOD_OCCLUSION_CULL_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_occlusion_cull_feature;

#endif
