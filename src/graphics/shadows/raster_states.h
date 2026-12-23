// raster_states - the game's rasterizer states for the shadow map, with what our maps need changed
//
// The game draws its casters with a few rasterizer states, whose depth bias suits its own map's texels. Ours have
// finer ones, so each of the game's states is made again with another bias, once, and kept: the maps ask for theirs
// at many draws. Any thread may ask (parallel_draws records the map's draws on several).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_RASTER_STATES_H
#define WSMOD_RASTER_STATES_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// What a state has in place of the game's.
typedef struct {
    INT depth_bias; ///< The constant depth bias, in steps of the map's depth.
    bool unscissored; ///< No scissor rectangle clips it.
    bool flattened; ///< What is past the map's ends in depth is flattened onto them, not clipped.
} WSModRasterChange;

/// Call to get one of the game's states as changed. It is made the first time; the least recently made is forgotten
/// when there is no more room.
///
/// @param device  The game's device.
/// @param game    The game's state.
/// @param change  What is changed.
/// @return Ours, with a reference for the caller; nullptr if it could not be made.
[[nodiscard]] ID3D11RasterizerState* wsmod_raster_states_get(ID3D11Device* device, ID3D11RasterizerState* game,
                                                             WSModRasterChange change);

#endif
