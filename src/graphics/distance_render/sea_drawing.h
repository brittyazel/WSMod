// sea_drawing - the passes that draw the far sea
//
// First how far away it is, into the game's two pictures of that, and a mark for each of its pixels; then, among the
// far land, into that one's depth, and the marks taken away where the land is in front; and last its waves, with the
// game's own shader (sea.hlsl). When each is due, far_sea knows. Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_SEA_DRAWING_H
#define WSMOD_DISTANCE_RENDER_SEA_DRAWING_H

#include "sea_map.h"

#include "../../platform/game/far_view.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once, when the game has made its device: makes what the sea is drawn with.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
/// @return False if something cannot be made (logged).
[[nodiscard]] bool wsmod_sea_drawing_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call when the sea around the player is another.
///
/// @param map  Where it is.
void wsmod_sea_drawing_set_cells(const WSModSeaMap* map);

/// Call when how much of each kind of wave there is around is another.
///
/// @param shares  That.
void wsmod_sea_drawing_set_shares(const WSModSeaShares shares);

/// Where the sea lies and what it is like.
typedef struct {
    float first_cell[2]; ///< The first cell of the map around the player, to the east and south of the player.
    uint32_t kind; ///< Which of the kinds of water there are it is.
    float shares_place[4]; ///< What the game's shader does to the place it reads the waves' shares at (WSModSeaWaves).
} WSModSeaPlace;

/// Call right after the game has put its own sea into its pictures, with those still bound: puts the far sea in, where
/// the game's is not, and marks it.
///
/// @param camera  How the scene is seen (far_camera); receives the size of the screen.
/// @param place   Where the sea lies.
/// @return False if what is bound is not what is expected there.
[[nodiscard]] bool wsmod_sea_drawing_put_distance(WSModFarConstants* camera, const WSModSeaPlace* place);

/// Call right after the game has drawn the waves of its own, the last of them those of our square: draws them on all
/// that has our marks, with what is bound but for the shader that makes the corners.
///
/// @param waves  There are any: else it is flat.
void wsmod_sea_drawing_surface(bool waves);

/// The game's picture of how far away the sea is, once the far sea is in it.
///
/// @return A view of it (x: meters along the view; 65504 where there is none).
[[nodiscard]] ID3D11ShaderResourceView* wsmod_sea_drawing_distance();

/// See wsmod_far_sea_put_in_land.
void wsmod_sea_drawing_put_in_land();

/// See wsmod_far_sea_unmark.
///
/// @param land_depth  The far land's depth.
void wsmod_sea_drawing_unmark(ID3D11ShaderResourceView* land_depth);

#endif
