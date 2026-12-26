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

/// As distance_render.hlsl does.
float wsmod_land_height_m(const uint16_t height) {
    return (float)height / WSMOD_HEIGHTS_A_METRE - (float)WSMOD_LAND_LOWEST_M;
}
