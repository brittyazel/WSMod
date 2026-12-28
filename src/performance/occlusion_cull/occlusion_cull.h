// occlusion_cull - finding the props, buildings, terrain tiles and far land in view that are hidden behind
// nearer things
//
// The game culls what it draws only by the camera's view (the frustum) and by size on screen: a building behind a
// wall is drawn. Every prop and terrain tile of the main camera's view goes through one test, FUN_14035bdf0 (is this
// box in the scene's view?), so an answer "no" there for a hidden box would give it exactly the state of one outside
// the view, which the rest of the game already handles (its shadow, for one, comes from the shadow map's own list).
//
// A box the game keeps that an earlier frame's depth says is hidden gets that answer: not in view. How it decides
// (occlusion_map.h, depth_readback.h):
// - FUN_14035fc90, the main camera's render of the world's scene, is hooked. On the way in, the scene's camera
//   (world.h) is read and the newest depth grid read back is turned into a map for it, its rows split between the
//   main thread and a pool of `threads` threads. When its main pass has drawn the G-buffer
//   (game/render_stage), this frame's depth buffer (the largest bound so far with a colour target of its
//   own size, so never the shadow map) is shrunk and sent back for a later frame: only opaque things are in it then,
//   never glass, water or particles drawn later. Where parallel_draws records every draw, none is bound by
//   then, and the last frame's is taken (scene_depth).
// - FUN_14035bdf0 is hooked through game/scene_view. Only while the main camera renders the world's scene, and
//   only for its calls from the prop list (FUN_1403640d0), the list of buildings' rooms (FUN_14035ac20,
//   hidden_rooms), the terrain tiles (FUN_1403613f0) and the far land (FUN_140362750), is a box the game keeps tested
//   against the map, and a hidden one answered 0. Meanwhile distance_render and lod ask the same of what they draw
//   (wsmod_scene_view_box_hidden). The shadow map (the same scene, from the light: FUN_140361040) is never tested
//   against it, so what is culled still casts its shadow.
// Characters are listed apart from props, and hide_characters leaves the hidden ones, and those beside the view, off
// their list (hidden_characters). Out of the shadow map it leaves the props that are out of the camera's view with
// their shadows (unseen_props).
// Every doubt counts as seen: no perspective camera, no depth grid or one more than 200 ms old (grid_age, which has it
// logged when that goes on), a box reaching the camera, part of a box over the sky or over a cell nothing landed in.
// Something that comes out from behind a moving thing (a character walking past) can show a few frames late: as many
// as the depth takes to come back. Experimental, on by default. The file wsmod\occlusion_cull_off turns it off while
// it is there; debug_count_only only counts; debug_log_counts logs the counts.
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
