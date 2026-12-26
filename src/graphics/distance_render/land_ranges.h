// land_ranges - how low and how high the ground around the player lies, piece by piece
//
// The heights themselves go to the graphics card. What stays here is enough for a box around a piece of land, so that
// it can be asked whether anything of that shows. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_RANGES_H
#define WSMOD_DISTANCE_RENDER_LAND_RANGES_H

#include "land_sizes.h"

#include "../../platform/game/land_squares.h"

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

/// The same for all the squares around the player, each in its place (land_squares). Zero-initialised it has none.
typedef struct {
    struct {
        bool there;
        WSModSquare square;
        WSModLandRanges ranges;
    } places[WSMOD_SQUARES];
} WSModRangeMap;

/// Call to put a square in, in place of the one that had its place.
///
/// @param map     The map.
/// @param square  The square.
/// @param ranges  Its lowest and highest heights.
void wsmod_range_map_put(WSModRangeMap* map, WSModSquare square, const WSModLandRanges* ranges);

/// Call to take what is in a place away.
///
/// @param map    The map.
/// @param place  The place.
void wsmod_range_map_clear(WSModRangeMap* map, size_t place);

/// Call to learn how low and how high a piece of the ground lies, with what is drawn up to on its far sides.
///
/// @param map    The map.
/// @param west   Its north-west corner, in the world, in metres.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Receives the lowest, in the world.
/// @param high   Receives the highest.
/// @return False if not all of that ground is there.
[[nodiscard]] bool wsmod_range_map_find(const WSModRangeMap* map, float west, float north, float side, float* low,
                                        float* high);

#endif
