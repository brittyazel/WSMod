// bc1 - pictures packed as BC1, in blocks of 4 x 4 pixels
//
// The game's map files hold some that way, and the graphics card reads it as it is. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_BC1_H
#define WSMOD_DISTANCE_RENDER_BC1_H

#include <stddef.h>
#include <stdint.h>

#define WSMOD_BC1_BLOCK_BYTES 8

/// Call to unpack a block.
///
/// @param block  The block, WSMOD_BC1_BLOCK_BYTES bytes.
/// @param four   It always has four colours (as a BC3 block's colours do); otherwise it can have three and black.
/// @param rgb    Receives its 16 pixels, row by row.
void wsmod_bc1_unpack(const uint8_t* block, bool four, uint8_t rgb[16][3]);

/// Call to unpack the last channel of a BC3 block, whose colours come after it as a BC1 block's.
///
/// @param block  The block's first 8 bytes.
/// @param alpha  Receives it for its 16 pixels, row by row.
void wsmod_bc3_alpha(const uint8_t* block, uint8_t alpha[16]);

/// Call to pack a picture.
///
/// @param rgb     Its pixels, three bytes each.
/// @param side    Its width and height, a multiple of 4.
/// @param blocks  Receives its blocks, (side / 4) * (side / 4) * WSMOD_BC1_BLOCK_BYTES bytes.
void wsmod_bc1_pack(const uint8_t* rgb, size_t side, uint8_t* blocks);

#endif
