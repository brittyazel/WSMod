// far_sea - the sea behind the view distance, drawn by the game as it draws its own
//
// The game draws the sea on the cells of 32 m it has loaded, in two steps (build 16042). FUN_140363090 puts how far
// away it is into a picture and marks its pixels in the stencil. FUN_1403638c0 draws the waves where that picture and
// the marks say. The fog of what is under water, the light on the surface, and the haze before it go by the two as
// well.
//
// So right after the first step the sea behind the view distance is put into the picture and marked, where the game has
// not marked its own (sea_drawing). Then the far land is drawn, and the marks are taken away where it is in front.
// After the second step the waves are drawn once more. Which kinds of wave, a cell says: one of the game's own is taken
// for all (sea_squares). How much of each there is the map files say, for each cell (sea_map, which land_ground fills).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FAR_SEA_H
#define WSMOD_DISTANCE_RENDER_FAR_SEA_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once, when the feature starts: checks the game's code and hooks it. Nothing changes before wsmod_far_sea_set.
///
/// @return False if it is not the build this knows or cannot be hooked (logged): the sea ends at the view distance.
[[nodiscard]] bool wsmod_far_sea_install();

/// Call once, when the game has made its device: makes what the sea is drawn with.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
/// @return False if something cannot be made (logged): the sea ends at the view distance.
bool wsmod_far_sea_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call at the end of each frame, on the thread that renders.
///
/// @param on  True to draw it from now on.
void wsmod_far_sea_set(bool on);

/// The picture the game has of how far along the view the sea is, for who draws the far land in the same picture.
///
/// @return A view of it (x: meters; 65504 where there is none); nullptr if none of the far sea is in this picture.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_far_sea_distance();

/// Call before the far land is drawn, with its depth and the depth state that draws what is nearest bound, and what
/// d3d11/fullscreen binds: puts all of the sea into that depth, so that nothing below it is drawn. Changes the pixel
/// shader, and its constants and textures that sea.hlsl has.
void wsmod_far_sea_put_in_land();

/// Call once the far land and all that stands on it are drawn, with the world's depth and the sea's distance bound
/// nowhere: takes the sea's marks away where they are in front of it. Changes the same, the targets, the depth state,
/// and what d3d11/fullscreen binds.
///
/// @param land_depth  That depth.
void wsmod_far_sea_unmark(ID3D11ShaderResourceView* land_depth);

#endif
