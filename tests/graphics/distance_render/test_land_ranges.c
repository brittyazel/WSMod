// test_land_ranges.c - host unit tests of `distance_render`'s `land_ranges`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/land_ranges.h"

#include <stddef.h>

static uint16_t g_heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS];

/// A peak and a pit show in the piece they are in, to its last height, and in no other.
static void test_pieces() {
    constexpr size_t across = WSMOD_LAND_HEIGHTS / WSMOD_RANGES;
    for (size_t row = 0; row < WSMOD_LAND_HEIGHTS; row++) {
        for (size_t column = 0; column < WSMOD_LAND_HEIGHTS; column++) {
            g_heights[row][column] = 1000;
        }
    }
    g_heights[3 * across - 1][5 * across - 1] = 60000; // row 2, column 4: its south-east corner
    g_heights[6 * across][across] = 7; // row 6, column 1: its north-west one
    WSModLandRanges ranges;
    wsmod_land_ranges(g_heights, &ranges);
    for (size_t row = 0; row < WSMOD_RANGES; row++) {
        for (size_t column = 0; column < WSMOD_RANGES; column++) {
            CHECK(ranges.high[row][column] == (row == 2 && column == 4 ? 60000 : 1000));
            CHECK(ranges.low[row][column] == (row == 6 && column == 1 ? 7 : 1000));
        }
    }
}

/// Heights are sixteenths of a metre from 2048 m below 0 on.
static void test_metres() {
    CHECK(wsmod_land_height_m(0) == -2048.0f);
    CHECK(wsmod_land_height_m(2048 * 16) == 0.0f);
    CHECK(wsmod_land_height_m(2048 * 16 + 24) == 1.5f);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_pieces();
    test_metres();
    return check_report();
}
