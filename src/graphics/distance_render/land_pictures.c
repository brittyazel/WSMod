// land_pictures.c - see land_pictures.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_pictures.h"

#include "../../utils/bc1.h"

#include <stddef.h>
#include <string.h>

/// Makes a picture half as large.
///
/// @param from      Its pixels.
/// @param side      Its width and height.
/// @param channels  How many bytes a pixel has.
/// @param to        Receives the smaller one; can be `from`.
static void halve(const uint8_t* from, const size_t side, const size_t channels, uint8_t* to) {
    const size_t half = side / 2;
    for (size_t y = 0; y < half; y++) {
        for (size_t x = 0; x < half; x++) {
            for (size_t channel = 0; channel < channels; channel++) {
                const uint8_t* corner = from + (2 * y * side + 2 * x) * channels + channel;
                const uint32_t sum = corner[0] + corner[channels] + corner[side * channels] +
                    corner[(side + 1) * channels];
                to[(y * half + x) * channels + channel] = (uint8_t)((sum + 2) / 4);
            }
        }
    }
}

/// Packs all sizes of a picture.
///
/// @param pixels  The picture, WSMOD_LAND_PIXELS across; lost.
/// @param sizes   How many sizes.
/// @param out     Receives them.
static void pack_sizes(uint8_t* pixels, const size_t sizes, uint8_t* out) {
    for (size_t i = 0; i < sizes; i++) {
        const size_t side = (size_t)WSMOD_LAND_PIXELS >> i;
        wsmod_bc1_pack(pixels, side, out);
        out += side * side / 2;
        halve(pixels, side, 3, pixels);
    }
}

/// Makes all sizes of the heights.
///
/// @param heights  The heights.
/// @param out      Receives them.
static void shrink_heights(const uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS], uint16_t* out) {
    memcpy(out, heights, WSMOD_LAND_HEIGHTS * WSMOD_LAND_HEIGHTS * sizeof *out);
    for (size_t side = WSMOD_LAND_HEIGHTS; side > 1; side /= 2) {
        const uint16_t* from = out;
        out += side * side;
        for (size_t y = 0; y < side / 2; y++) {
            for (size_t x = 0; x < side / 2; x++) {
                const uint16_t* corner = from + 2 * y * side + 2 * x;
                const uint32_t sum = corner[0] + corner[1] + corner[side] + corner[side + 1];
                out[y * (side / 2) + x] = (uint16_t)((sum + 2) / 4);
            }
        }
    }
}

/// The heights stay exact; the other two are packed.
void wsmod_square_pictures(WSModLandGround* ground, WSModSquarePictures* out) {
    shrink_heights(ground->heights, out->heights);
    pack_sizes(ground->shares[0][0], WSMOD_SHARE_SIZES, out->shares);
    pack_sizes(ground->tint[0][0], WSMOD_TINT_SIZES, out->tint);
}

/// Each from the one before.
void wsmod_layer_pictures(WSModLayerPictures* pictures) {
    uint8_t* from = pictures->pixels[0];
    size_t side = WSMOD_GROUND_LAYER_SIDE;
    for (size_t size = 1; size < WSMOD_LAYER_SIZES; size++) {
        uint8_t* to = from + side * side * 4;
        halve(from, side, 4, to);
        from = to;
        side /= 2;
    }
}
