// far_land - the land behind the view distance, drawn of the ground it is made of
//
// The game draws it in one function, FUN_140362750 (build 16042): the land's shape filled with the sky's colours, from
// the view distance on. For the world's scene that function is left out, and once the detailed world is lit and all its
// haze is over it (game/render_stage), the land is drawn as patches (land_patches) of the ground the game has there
// close by (land_ground), lit like everything outdoors by the sun or moon and the sky (land_drawing).
//
// From three quarters of the view distance on the world's ground goes over into it, a little at first and all of it at
// the end: so nothing changes all at once as the player walks. What stands on the ground does not: the game fades that
// out itself. It has to be at that moment. Any haze laid later would lie twice over the ground, but not over the land
// behind that; and the sky's own lights, an aurora's say, drawn right after the game's far land wherever nothing solid
// is, would fall on ours and not on the ground.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FAR_LAND_H
#define WSMOD_DISTANCE_RENDER_FAR_LAND_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once, when the feature starts: checks the game's code and hooks it. Nothing changes before wsmod_far_land_set.
///
/// @return False if it is not the build this knows or cannot be hooked (logged): the far land stays the game's.
[[nodiscard]] bool wsmod_far_land_install();

/// Call once, when the game has made its device: makes what the land is drawn with.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
/// @return False if something cannot be made (logged): the far land stays the game's.
[[nodiscard]] bool wsmod_far_land_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call at the end of each frame, on the thread that renders.
///
/// @param on          True to draw the world's far land from now on, whose ground has to be there
///                    (wsmod_land_ground_ready); false for the game's.
/// @param with_trees  Whether the trees on it are drawn too.
void wsmod_far_land_set(bool on, bool with_trees);

#endif
