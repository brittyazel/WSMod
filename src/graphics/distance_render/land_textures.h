// land_textures - the ground of the land around the player, on the graphics card
//
// Textures that wrap round, with WSMOD_SQUARES_ACROSS squares in each direction (land_squares says which place a square
// has), and an array of the textures the ground is mixed from. Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_TEXTURES_H
#define WSMOD_DISTANCE_RENDER_LAND_TEXTURES_H

#include "land_pictures.h"
#include "../../platform/game/land_squares.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// The textures, in the order distance_render.hlsl reads them in.
typedef enum {
    WSMOD_GROUND_HEIGHTS, ///< 256 pixels a square: 1/65535 is 1/16 m, from -2048 m on.
    WSMOD_GROUND_CELLS, ///< 16 pixels a square: the four textures a cell of 32 m is mixed from; all 0: no ground.
    WSMOD_GROUND_SHARES, ///< 512 pixels a square: how much there is of the first three; 4 sizes.
    WSMOD_GROUND_TINT, ///< 512 pixels a square: twice this times the mix is the ground's colour.
    WSMOD_GROUND_LAYERS, ///< An array of the textures; the last channel is how many metres one covers, / 255.
    WSMOD_GROUND_TEXTURES
} WSModGroundTexture;

/// How many ground textures there is room for; slot 0 stands for none.
#define WSMOD_LAYER_SLOTS 256

/// Which slots a square's cells have their ground textures in.
typedef struct {
    uint8_t slots[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS][WSMOD_CELL_LAYERS];
} WSModCells;

/// Call once to make them, without ground.
///
/// @param context  The game's immediate context, which is kept.
/// @return False if one cannot be made (logged).
[[nodiscard]] bool wsmod_land_textures_make(ID3D11DeviceContext* context);

/// Call to put a square in. It is seen from then on.
///
/// @param place     Its place.
/// @param pictures  Its pictures.
/// @param cells     Its cells; their ground textures are there already.
void wsmod_land_textures_put_square(size_t place, const WSModSquarePictures* pictures, const WSModCells* cells);

/// Call to take the square in a place away: there is no ground there from then on.
///
/// @param place  The place.
void wsmod_land_textures_clear_square(size_t place);

/// Call to put a ground texture in.
///
/// @param slot      Its slot.
/// @param pictures  Its pictures.
void wsmod_land_textures_put_layer(size_t slot, const WSModLayerPictures* pictures);

/// Call to get at them, once they are made.
///
/// @return WSMOD_GROUND_TEXTURES views.
[[nodiscard]] ID3D11ShaderResourceView* const* wsmod_land_textures_views();

#endif
