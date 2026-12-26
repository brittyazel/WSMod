// land_pictures - a square of land, and a texture of the ground, made ready for the graphics card
//
// Every picture comes in several sizes, each half as large as the one before, so that what is far away does not
// flicker: they are worked out here, on the thread that reads the land, and packed as the card has them. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_PICTURES_H
#define WSMOD_DISTANCE_RENDER_LAND_PICTURES_H

#include "ground_layer.h"
#include "land_file.h"

#include <stdint.h>

/// How many sizes each picture has: the heights down to a pixel a square, the shares down to a block a cell, the tint
/// down to a block a square, the ground textures down to 4 pixels.
#define WSMOD_HEIGHT_SIZES 9
#define WSMOD_SHARE_SIZES 4
#define WSMOD_TINT_SIZES 8
#define WSMOD_LAYER_SIZES 6

/// All sizes of a square picture together, in pixels, are less than this many times the full size.
#define WSMOD_ALL_SIZES(side) ((side) * (side) * 4 / 3 + 1)

/// A square's pictures, each one's sizes one after the other, the full one first.
typedef struct {
    uint16_t heights[WSMOD_ALL_SIZES(WSMOD_LAND_HEIGHTS)];
    uint8_t shares[WSMOD_ALL_SIZES(WSMOD_LAND_PIXELS) / 2 + 8]; ///< BC1: half a byte a pixel.
    uint8_t tint[WSMOD_ALL_SIZES(WSMOD_LAND_PIXELS) / 2 + 8]; ///< The same.
} WSModSquarePictures;

/// A ground texture's, the same way, four bytes a pixel.
typedef struct {
    uint8_t pixels[WSMOD_ALL_SIZES(WSMOD_GROUND_LAYER_SIDE)][4];
} WSModLayerPictures;

/// Call to make a square's.
///
/// @param ground  Its ground; its shares and tint are lost.
/// @param out     Receives them.
void wsmod_square_pictures(WSModLandGround* ground, WSModSquarePictures* out);

/// Call to make a ground texture's smaller sizes.
///
/// @param pictures  Its full size (wsmod_ground_layer_read); receives the others.
void wsmod_layer_pictures(WSModLayerPictures* pictures);

#endif
