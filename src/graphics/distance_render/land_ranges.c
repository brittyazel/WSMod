// land_ranges.c - see land_ranges.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_ranges.h"

#include <stddef.h>

/// Goes through the heights once.
void wsmod_land_ranges(const uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS], WSModLandRanges* out) {
    constexpr size_t across = WSMOD_LAND_HEIGHTS / WSMOD_RANGES;
    for (size_t row = 0; row < WSMOD_RANGES; row++) {
        for (size_t column = 0; column < WSMOD_RANGES; column++) {
            uint16_t low = UINT16_MAX;
            uint16_t high = 0;
            for (size_t i = 0; i < across * across; i++) {
                const uint16_t height = heights[row * across + i / across][column * across + i % across];
                low = height < low ? height : low;
                high = height > high ? height : high;
            }
            out->low[row][column] = low;
            out->high[row][column] = high;
        }
    }
}

/// Turns a height as the files count them into metres in the world, as distance_render.hlsl does.
///
/// @param height  The height.
/// @return Where that is.
static float height_m(const uint16_t height) {
    return (float)height / WSMOD_HEIGHTS_A_METRE - (float)WSMOD_LAND_LOWEST_M;
}

/// A copy.
void wsmod_range_map_put(WSModRangeMap* map, const WSModSquare square, const WSModLandRanges* ranges) {
    const size_t place = wsmod_square_place(square);
    map->places[place].there = true;
    map->places[place].square = square;
    map->places[place].ranges = *ranges;
}

/// The heights stay, unread.
void wsmod_range_map_clear(WSModRangeMap* map, const size_t place) {
    map->places[place].there = false;
}

/// Which piece a metre is in, counted from the first of the world.
///
/// @param metres  The place, in the world; a whole number but for its rounding, as it was worked out from the player.
/// @return The piece; below 0 past the world's edge.
static int32_t piece_at(const float metres) {
    constexpr float edge = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
    const float from_edge = metres + edge + 0.5f;
    return from_edge < 0.0f ? -1 : (int32_t)from_edge / WSMOD_RANGE_M;
}

/// The heights on the far sides belong to the next pieces, so those are looked at too.
bool wsmod_range_map_find(const WSModRangeMap* map, const float west, const float north, const float side, float* low,
                          float* high) {
    const int32_t first_column = piece_at(west);
    const int32_t first_row = piece_at(north);
    const int32_t last_column = piece_at(west + side);
    const int32_t last_row = piece_at(north + side);
    if (first_column < 0 || first_row < 0) {
        return false;
    }
    uint16_t lowest = UINT16_MAX;
    uint16_t highest = 0;
    for (int32_t row = first_row; row <= last_row; row++) {
        for (int32_t column = first_column; column <= last_column; column++) {
            const WSModSquare square = {.column = column / WSMOD_RANGES, .row = row / WSMOD_RANGES};
            const size_t place = wsmod_square_place(square);
            if (!map->places[place].there || map->places[place].square.column != square.column ||
                map->places[place].square.row != square.row) {
                return false;
            }
            const WSModLandRanges* ranges = &map->places[place].ranges;
            const uint16_t piece_low = ranges->low[row % WSMOD_RANGES][column % WSMOD_RANGES];
            const uint16_t piece_high = ranges->high[row % WSMOD_RANGES][column % WSMOD_RANGES];
            lowest = piece_low < lowest ? piece_low : lowest;
            highest = piece_high > highest ? piece_high : highest;
        }
    }
    *low = height_m(lowest);
    *high = height_m(highest);
    return true;
}
