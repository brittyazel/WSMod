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

static WSModRangeMap g_map;

/// Puts a square in whose every piece is as low and as high as given.
///
/// @param column  Its column.
/// @param row     Its row.
/// @param low     In sixteenths of a metre from -2048 m on.
/// @param high    The same.
static void put(const int32_t column, const int32_t row, const uint16_t low, const uint16_t high) {
    WSModLandRanges ranges;
    for (size_t i = 0; i < WSMOD_RANGES * WSMOD_RANGES; i++) {
        ranges.low[i / WSMOD_RANGES][i % WSMOD_RANGES] = low;
        ranges.high[i / WSMOD_RANGES][i % WSMOD_RANGES] = high;
    }
    const WSModSquare square = {.column = column, .row = row};
    wsmod_range_map_put(&g_map, square, &ranges);
}

/// Whether a piece of ground is known to lie so.
static bool lies(const float west, const float north, const float side, const float low, const float high) {
    float found_low = 0.0f;
    float found_high = 0.0f;
    return wsmod_range_map_find(&g_map, west, north, side, &found_low, &found_high) && found_low == low &&
        found_high == high;
}

/// Heights are sixteenths of a metre from 2048 m below 0 on; a piece's far sides belong to the next squares.
static void test_map() {
    float low;
    float high;
    CHECK(!wsmod_range_map_find(&g_map, 0.0f, 0.0f, 64.0f, &low, &high)); // nothing is there
    put(64, 64, 2048 * 16, 2048 * 16 + 24); // from 0, 0 to 512, 512
    CHECK(lies(0.0f, 0.0f, 64.0f, 0.0f, 1.5f) && lies(256.0f, 320.0f, 128.0f, 0.0f, 1.5f));
    CHECK(!wsmod_range_map_find(&g_map, 448.0f, 0.0f, 64.0f, &low, &high)); // reaches up to the next square
    CHECK(!wsmod_range_map_find(&g_map, 0.0f, 448.0f, 64.0f, &low, &high)); // the same to the south
    CHECK(!wsmod_range_map_find(&g_map, -64.0f, 0.0f, 64.0f, &low, &high));
    put(65, 64, 0, 2048 * 16 + 160);
    CHECK(lies(448.0f, 0.0f, 64.0f, -2048.0f, 10.0f) && lies(384.0f, 0.0f, 64.0f, 0.0f, 1.5f));
    put(63, 63, 16, 32);
    CHECK(lies(-512.0f, -512.0f, 128.0f, -2047.0f, -2046.0f));
    CHECK(!wsmod_range_map_find(&g_map, -40000.0f, 0.0f, 64.0f, &low, &high)); // past the world's edge
}

/// A corner worked out from the player is off by a little: it is still the piece's own, and not the one before.
static void test_rounding() {
    WSModLandRanges ranges = {};
    ranges.high[0][1] = 2048 * 16 + 800; // the piece from 64, 0 on is up to 50 m high
    ranges.high[0][4] = 2048 * 16 + 1600;
    const WSModSquare square = {.column = 66, .row = 64}; // from 1024, 0
    wsmod_range_map_put(&g_map, square, &ranges);
    CHECK(lies(1151.99f, 0.01f, 64.0f, -2048.0f, -2048.0f) && lies(1152.01f, -0.01f, 64.0f, -2048.0f, -2048.0f));
    CHECK(lies(1087.99f, 0.0f, 64.0f, -2048.0f, 50.0f) && lies(1088.01f, 0.0f, 64.0f, -2048.0f, 50.0f));
    CHECK(lies(1151.99f, 0.0f, 128.0f, -2048.0f, 100.0f)); // its far side is in the piece from 1280 on
}

/// Past the world's edge there is nothing, also beside a square that lies at it.
static void test_edge() {
    put(0, 64, 0, 16);
    float low;
    float high;
    CHECK(lies(-32768.0f, 0.0f, 64.0f, -2048.0f, -2047.0f));
    CHECK(!wsmod_range_map_find(&g_map, -32832.0f, 0.0f, 64.0f, &low, &high));
    put(64, 0, 0, 16);
    CHECK(!wsmod_range_map_find(&g_map, 0.0f, -32832.0f, 64.0f, &low, &high));
}

/// A square that takes another's place is not taken for it, nor one that was taken away for being there.
static void test_places() {
    put(64 + WSMOD_SQUARES_ACROSS, 64, 0, 16);
    float low;
    float high;
    CHECK(!wsmod_range_map_find(&g_map, 0.0f, 0.0f, 64.0f, &low, &high));
    CHECK(lies(512.0f * WSMOD_SQUARES_ACROSS, 0.0f, 64.0f, -2048.0f, -2047.0f));
    const WSModSquare square = {.column = 63, .row = 63};
    wsmod_range_map_clear(&g_map, wsmod_square_place(square));
    CHECK(!wsmod_range_map_find(&g_map, -512.0f, -512.0f, 128.0f, &low, &high));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_pieces();
    test_map();
    test_rounding();
    test_places();
    test_edge();
    return check_report();
}
