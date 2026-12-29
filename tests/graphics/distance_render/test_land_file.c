// test_land_file.c - host unit tests of `distance_render`'s `land_file`, on a file made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/land_file.h"

#include <stdlib.h>
#include <string.h>

static uint8_t g_file[64 * 1024];
static size_t g_size;
static WSModLandGround g_ground;
static uint8_t g_sea; ///< The byte of the next cell that has one for the sea.

/// Adds bytes to the file.
///
/// @param bytes  The bytes; nullptr: zeros.
/// @param count  How many.
static void add(const void* bytes, const size_t count) {
    CHECK(g_size + count <= sizeof g_file);
    if (bytes) {
        memcpy(g_file + g_size, bytes, count);
    }
    else {
        memset(g_file + g_size, 0, count);
    }
    g_size += count;
}

/// Adds a number of 32 bits.
///
/// @param number  It.
static void add_number(const uint32_t number) {
    add(&number, sizeof number);
}

/// Starts a file.
static void begin() {
    g_size = 0;
    add("aera", 4);
    add_number(0);
    add("KNHC", 4);
    add_number(0); // its size: end() writes it
}

/// Ends it.
///
/// @return What reading it gives.
static bool end() {
    const uint32_t cells = (uint32_t)(g_size - 16);
    memcpy(g_file + 12, &cells, sizeof cells);
    return wsmod_land_file_read(g_file, g_size, &g_ground);
}

/// Adds a cell's record with heights, ground textures, a tint, and shares, and parts between them.
///
/// @param skipped  How many cells without one come before it.
/// @param flags    Its parts; some have to be among them.
/// @param height   Its heights: this and one more for each to the east, two for each to the south.
static void add_cell(const uint32_t skipped, const uint32_t flags, const uint16_t height) {
    const size_t head = g_size;
    add_number(0);
    add_number(flags);
    for (uint32_t y = 0; flags & 1 && y < 19; y++) {
        for (uint32_t x = 0; x < 19; x++) {
            const uint16_t number = (uint16_t)((height + x + 2 * y) | 0x8000);
            add(&number, sizeof number);
        }
    }
    const uint32_t layers[4] = {44, 43, 400, 0x80000000}; // the last is no number of a texture
    add(layers, sizeof layers);
    add(nullptr, flags & 1u << 2 ? 8450 : 0);
    add(nullptr, 64 + 16);
    for (size_t i = 0; i < 17 * 17; i++) {
        // BC3: white in the first block of a row, black in the others
        const uint8_t block[16] = {[8] = i % 17 == 0 ? 0xff : 0, [9] = i % 17 == 0 ? 0xff : 0};
        add(block, sizeof block);
    }
    add(nullptr, flags & 1u << 16 ? 4096 : 0);
    for (size_t i = 0; i < 17 * 17; i++) {
        // BC1: red in the first row, blue below
        const uint8_t block[8] = {i < 17 ? 0x00 : 0x1f, i < 17 ? 0xf8 : 0x00};
        add(block, sizeof block);
    }
    add(nullptr, flags & 1u << 18 ? 2312 : 0);
    for (size_t i = 0; i < 17 * 17 && flags & 1u << 19; i++) {
        // BC1: all of one color
        const uint8_t block[8] = {0x00, 0x55, 0x40, 0x05};
        add(block, sizeof block);
    }
    add(&g_sea, flags & 1u << 21 ? 1 : 0);
    const uint32_t waves[4] = {80, 0, 139, 140};
    add(waves, flags & 1u << 22 ? sizeof waves : 0);
    add(nullptr, 7); // parts that are not known come after those used
    const uint32_t record = (uint32_t)(g_size - head - 4) | skipped << 24;
    memcpy(g_file + head, &record, sizeof record);
}

static constexpr uint32_t USUAL = 1u << 0 | 1u << 1 | 1u << 6 | 1u << 7 | 1u << 13 | 1u << 17 | 1u << 28;

/// Checks a cell made by add_cell.
///
/// @param cell    Which cell.
/// @param height  Its heights' number.
static void check_cell(const size_t cell, const uint32_t height) {
    const size_t row = cell / 16;
    const size_t column = cell % 16;
    // the first height of the cell itself is behind the rim, and twice the file's number
    CHECK(g_ground.heights[row * 16][column * 16] == (height + 3) * 2);
    CHECK(g_ground.heights[row * 16 + 15][column * 16 + 15] == (height + 16 + 32) * 2);
    CHECK(g_ground.layers[cell][0] == 44 && g_ground.layers[cell][2] == 400 && g_ground.layers[cell][3] == 0);
    const uint8_t* tint = g_ground.tint[row * 32][column * 32 + 1];
    CHECK(tint[0] == 255 && tint[2] == 255 && g_ground.tint[row * 32 + 31][column * 32 + 2][0] == 0);
    const uint8_t* first = g_ground.shares[row * 32 + 1][column * 32 + 31];
    CHECK(first[0] == 255 && first[2] == 0 && g_ground.shares[row * 32 + 2][column * 32][2] == 255);
}

/// Cells are where the records say, whatever parts they have.
static void test_cells() {
    begin();
    add_cell(0, USUAL, 100);
    add_cell(20, USUAL | 1u << 16, 300); // cell 21
    add_cell(0, USUAL | 1u << 2, 500);
    CHECK(end());
    check_cell(0, 100);
    check_cell(21, 300);
    check_cell(22, 500);
    CHECK(g_ground.layers[1][0] == 0 && g_ground.tint[0][32][0] == 128 && g_ground.shares[0][32][0] == 0);
}

/// A cell with textures but no heights is flat ground at the height its neighbors have at that edge, 1/8 m below
/// -1024; so is what has no record, which has no ground.
static void test_flat() {
    begin();
    add_cell(0, USUAL & ~1u, 0);
    add_cell(0, USUAL, 200);
    CHECK(end());
    for (size_t i = 0; i < 16; i++) {
        CHECK((float)g_ground.heights[i][15 - i] / WSMOD_HEIGHTS_A_METER - WSMOD_LAND_LOWEST_M == -1024.125f);
    }
    CHECK(g_ground.layers[0][0] == 44 && g_ground.layers[0][2] == 400);
    check_cell(1, 200);
    CHECK(g_ground.heights[16][0] == g_ground.heights[0][0] && g_ground.layers[16][0] == 0);
}

/// A cell with a part that is not known before those used has no ground; the next one does.
static void test_unknown() {
    begin();
    add_cell(0, USUAL | 1u << 4, 100);
    add_cell(0, USUAL, 200);
    CHECK(end());
    CHECK(g_ground.layers[0][0] == 0 && g_ground.layers[1][0] == 44);
}

/// The sea is over a cell with a record unless that has a byte that says it is not, or cannot be read.
static void test_sea() {
    begin();
    add_cell(0, USUAL, 100);
    g_sea = 0;
    add_cell(0, USUAL | 1u << 18 | 1u << 21, 100);
    g_sea = 1;
    add_cell(0, USUAL | 1u << 18 | 1u << 21, 100);
    g_sea = 2;
    add_cell(1, USUAL | 1u << 21, 100); // cell 4
    add_cell(0, USUAL | 1u << 4, 100);
    CHECK(end());
    CHECK(g_ground.sea[0] && !g_ground.sea[1] && g_ground.sea[2] && !g_ground.sea[3]);
    CHECK(!g_ground.sea[4] && !g_ground.sea[5] && !g_ground.sea[6]);
    check_cell(1, 100);
}

/// The waves of a cell are its kinds and how much of each there is in the middle; a cell without the sea, or without
/// one of the two parts, has none.
static void test_waves() {
    static constexpr uint32_t WAVES = 1u << 19 | 1u << 22;
    begin();
    add_cell(0, USUAL | WAVES, 100);
    add_cell(0, USUAL | 1u << 19, 100);
    add_cell(0, USUAL | 1u << 22, 100);
    g_sea = 0;
    add_cell(0, USUAL | WAVES | 1u << 21, 100);
    CHECK(end());
    const WSModCellWaves* waves = g_ground.waves;
    CHECK(waves[0].kinds[0] == 80 && waves[0].kinds[1] == 0 && waves[0].kinds[2] == 139 && waves[0].kinds[3] == 140);
    // all of the first color, 0x5500: 10 of 31 of red, 40 of 63 of green
    CHECK(waves[0].shares[0] == 82 && waves[0].shares[1] == 162 && waves[0].shares[2] == 0);
    CHECK(waves[0].shares[3] == 255 - 82 - 162);
    for (size_t i = 1; i < 5; i++) {
        CHECK(waves[i].kinds[0] == 0 && waves[i].kinds[3] == 0 && waves[i].shares[3] == 0);
    }
}

/// A record that is shorter than its parts gives no ground, and nothing past it is read.
static void test_short() {
    begin();
    add_cell(0, USUAL, 100);
    for (uint32_t record = 4; record < 7700; record += 333) {
        uint8_t* cut = malloc(16 + 4 + record); // so that reading past the end is seen
        CHECK(cut != nullptr);
        if (!cut) {
            return;
        }
        memcpy(cut, g_file, 16 + 4 + record);
        const uint32_t cells = 4 + record;
        memcpy(cut + 12, &cells, sizeof cells);
        memcpy(cut + 16, &record, sizeof record);
        CHECK(wsmod_land_file_read(cut, 16 + 4 + record, &g_ground) && g_ground.layers[0][0] == 0);
        free(cut);
    }
}

/// Something else is no map file, and one cut short gives what is whole.
static void test_broken() {
    begin();
    add_cell(0, USUAL, 100);
    add_cell(0, USUAL, 200);
    CHECK(end());
    const size_t whole = g_size;
    for (size_t size = 0; size < whole; size += 61) {
        uint8_t* cut = malloc(size + 1); // so that reading past the end is seen
        CHECK(cut != nullptr);
        if (!cut) {
            return;
        }
        memcpy(cut, g_file, size);
        CHECK(wsmod_land_file_read(cut, size, &g_ground) == (size >= 16));
        CHECK(g_ground.layers[1][0] == 0);
        free(cut);
    }
    g_file[0] = 'x';
    CHECK(!wsmod_land_file_read(g_file, whole, &g_ground));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_cells();
    test_flat();
    test_unknown();
    test_sea();
    test_waves();
    test_short();
    test_broken();
    return check_report();
}
