// land_ground - the ground of the land around the player, as textures
//
// What the game mixes the ground from close by, read from the same files (land_file, layer_table, ground_texture), at
// the size it is seen at from far away. A thread of its own reads them from the game's archives, the nearest square
// first, and the thread that renders puts them into the textures. Where there is no ground, or not yet, the numbers of
// its textures are all 0.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_GROUND_H
#define WSMOD_DISTANCE_RENDER_LAND_GROUND_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// The textures, in the order distance_render.hlsl reads them in. All but the last hold WSMOD_SQUARES_ACROSS squares in
/// each direction and wrap round.
typedef enum {
    WSMOD_GROUND_HEIGHTS, ///< 256 pixels a square: 1/65535 is 1/16 m, from -2048 m on.
    WSMOD_GROUND_CELLS, ///< 16 pixels a square: the four textures a cell of 32 m is mixed from.
    WSMOD_GROUND_SHARES, ///< 512 pixels a square: how much there is of the first three; 4 sizes.
    WSMOD_GROUND_TINT, ///< 512 pixels a square: twice this times the mix is the ground's colour.
    WSMOD_GROUND_LAYERS, ///< An array of the textures; the last channel is how many metres one covers, / 255.
    WSMOD_GROUND_TEXTURES
} WSModGroundTexture;

/// Call once, when the feature starts: checks the code that reads the game's files.
///
/// @return False if it is not the build this knows (logged).
[[nodiscard]] bool wsmod_land_ground_known();

/// Call once a frame on the thread that renders: before the far land is drawn, or without it, to have the land read
/// already. At the first call it makes the textures and starts the thread.
///
/// @param context  The game's immediate context.
/// @param scene    The world's scene.
/// @param camera   Where the camera is, three floats.
/// @return WSMOD_GROUND_TEXTURES views, or nullptr if there are none (logged once).
[[nodiscard]] ID3D11ShaderResourceView* const* wsmod_land_ground_views(ID3D11DeviceContext* context,
                                                                       const uint8_t* scene, const float camera[3]);

/// Call after wsmod_land_ground_views, on its thread, to learn how low and how high a piece of the ground lies.
///
/// @param west   Its north-west corner, in the world, in metres.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Receives the lowest, in the world.
/// @param high   Receives the highest.
/// @return False if not all of that ground is there.
[[nodiscard]] bool wsmod_land_ground_range(float west, float north, float side, float* low, float* high);

/// Call when the player is not in the world: nothing more is read until wsmod_land_ground_views is called again.
void wsmod_land_ground_pause();

/// Call to learn whether the square the camera is in is there, which stands for those around it.
///
/// @return True if so, as of the last call of wsmod_land_ground_views.
[[nodiscard]] bool wsmod_land_ground_here();

#endif
