// shadow_reuse - the sun's shadow map drawn every second frame, and used again in the one between
//
// Drawing the map takes the main thread 0.9 to 2.3 ms in a city (what is in its view listed, posed, queued and
// drawn), and the graphics card about 2. Used again it takes neither: the lighting works out where a point falls on
// the map from where the map lies in the world and this frame's camera, so shadows stay in place as the camera
// moves; only what moves itself has its shadow a frame late. The characters around the player, whose shadows are
// crisp enough to show it, are drawn in every frame all the same, into a map of their own, and what else is around the
// player in the frames that use the map again, into another (shadow_characters).
// reuse_rule says in which frames; game/scene_view leaves the render out and puts back what the last one left. The
// zoom (shadow_refit) is fixed as the map is drawn, so it stays the one the map was drawn with; the filter runs
// every frame as before.
//
// The file wsmod\reuse_shadow_map_off has the map drawn every frame while it is there, to compare. With debug_log_cost,
// how often it was drawn, and why, is logged every 10 seconds.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_REUSE_H
#define WSMOD_SHADOW_REUSE_H

/// Call once, from the feature's apply. Logs what happened; if the game's code is not known, the map is drawn every
/// frame, as before.
///
/// @param log_counts  debug_log_cost
void wsmod_shadow_reuse_install(bool log_counts);

#endif
