// land_ranges - how low and how high the ground lies, piece by piece
//
// The heights themselves go to the graphics card. What stays here is enough for a box around a piece of land, so that
// it can be asked whether anything of that shows. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_RANGES_H
#define WSMOD_DISTANCE_RENDER_LAND_RANGES_H

#include "land_sizes.h"

#include <stdint.h>

/// How long a piece's side is, in metres, and how many a square has in each direction.
#define WSMOD_RANGE_M 64
#define WSMOD_RANGES (WSMOD_SQUARE_M / WSMOD_RANGE_M)

/// A square's lowest and highest heights, as the files count them (land_sizes.h).
typedef struct {
    uint16_t low[WSMOD_RANGES][WSMOD_RANGES];
    uint16_t high[WSMOD_RANGES][WSMOD_RANGES];
} WSModLandRanges;

/// Call to find a square's.
///
/// @param heights  Its heights, row by row from the north.
/// @param out      Receives them.
void wsmod_land_ranges(const uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS], WSModLandRanges* out);

/// Call to turn a height as the files count them into metres.
///
/// @param height  The height.
/// @return Where that is in the world.
[[nodiscard]] float wsmod_land_height_m(uint16_t height);

#endif
