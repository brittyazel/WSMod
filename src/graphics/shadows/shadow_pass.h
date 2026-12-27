// shadow_pass - the world's shadow map's pass, split between the game's map and the two around the player
//
// The game draws its shadow map as one pass of its render queue. Around that, this module has the characters near the
// player taken out of it (near_casters) and drawn into a map of their own after it (near_draws, near_maps).
//
// The game's map is drawn every second frame (shadow_reuse). A crisp shadow drawn that seldom shows twice as its
// character runs: in its place, then a step behind. So in the frames between, the game renders what is around the
// player alone (game/scene_view), the characters into their map, the rest into the scenery's: the game binds its own
// map and clears it as ever, and the feature has that clear left out while wsmod_shadow_pass_around. The scenery map is
// drawn in each of those frames (in every second of them, a big character walking by was shaded by where it had been,
// all of it, and flickered), whether or not there are characters.
//
// The filter (filter_ps) takes the darkest of the three maps. A shadow from either of ours darkens the sky's light too,
// so it shows where a tree already takes the sun; the scenery's less, the higher above the ground what casts it is.
//
// Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_PASS_H
#define WSMOD_SHADOW_PASS_H

#include "shadow_filter.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once, from the feature's apply. Logs what happened; if the game's code is not known, the characters stay in the
/// game's map.
void wsmod_shadow_pass_install();

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
void wsmod_shadow_pass_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call when the game replaces its device.
void wsmod_shadow_pass_device_lost();

/// Whether only what is around the player is being rendered: the game's map must keep what it holds.
///
/// @return True while it is.
[[nodiscard]] bool wsmod_shadow_pass_around();

/// Call at a lighting draw that reads the map, for the filter.
///
/// @return The two maps and how they are looked up; no view for one that holds nothing.
[[nodiscard]] WSModShadowFilterMaps wsmod_shadow_pass_maps();

#endif
