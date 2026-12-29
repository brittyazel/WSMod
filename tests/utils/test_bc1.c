// test_bc1.c - host unit tests of `distance_render`'s `bc1`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/bc1.h"

#include <stdlib.h>
#include <string.h>

/// A block made by hand: red and blue, and what lies between; with the smaller number first, three colors and black.
static void test_unpack() {
    const uint8_t larger_first[WSMOD_BC1_BLOCK_BYTES] = {0x00, 0xf8, 0x1f, 0x00, 0xe4, 0xe4, 0xe4, 0xe4};
    uint8_t rgb[16][3];
    wsmod_bc1_unpack(larger_first, false, rgb);
    CHECK(rgb[0][0] == 255 && rgb[0][2] == 0 && rgb[1][0] == 0 && rgb[1][2] == 255);
    CHECK(rgb[2][0] == 170 && rgb[2][2] == 85 && rgb[3][0] == 85 && rgb[3][2] == 170 && rgb[12][0] == 255);
    const uint8_t smaller_first[WSMOD_BC1_BLOCK_BYTES] = {0x1f, 0x00, 0x00, 0xf8, 0xe4, 0xe4, 0xe4, 0xe4};
    wsmod_bc1_unpack(smaller_first, false, rgb);
    CHECK(rgb[2][0] == 127 && rgb[2][2] == 127 && rgb[3][0] == 0 && rgb[3][2] == 0);
    wsmod_bc1_unpack(smaller_first, true, rgb); // as in BC3 there is no black
    CHECK(rgb[2][0] == 85 && rgb[2][2] == 170 && rgb[3][0] == 170 && rgb[3][2] == 85);
}

/// What is packed comes out nearly as it was: one color, two, and a slope from one to another; block by block.
static void test_pack() {
    uint8_t picture[8][8][3];
    for (size_t y = 0; y < 8; y++) {
        for (size_t x = 0; x < 8; x++) {
            const bool right = x >= 4;
            const bool low = y >= 4;
            picture[y][x][0] = right && x % 2 ? 255 : 40;
            if (low) {
                picture[y][x][0] = (uint8_t)(x % 4 * 60);
            }
            picture[y][x][1] = right && !low ? 200 : 90;
            picture[y][x][2] = low && right ? 250 : 10;
        }
    }
    uint8_t blocks[4 * WSMOD_BC1_BLOCK_BYTES];
    wsmod_bc1_pack(picture[0][0], 8, blocks);
    for (size_t block = 0; block < 4; block++) {
        uint8_t rgb[16][3];
        wsmod_bc1_unpack(blocks + block * WSMOD_BC1_BLOCK_BYTES, false, rgb);
        for (size_t i = 0; i < 16; i++) {
            const uint8_t* was = picture[block / 2 * 4 + i / 4][block % 2 * 4 + i % 4];
            for (size_t channel = 0; channel < 3; channel++) {
                CHECK(abs(rgb[i][channel] - was[channel]) <= 8);
            }
        }
    }
}

/// The last channel of a BC3 block: seven steps between its ends, or five and the two extremes.
static void test_alpha() {
    uint8_t alpha[16];
    const uint8_t seven[8] = {210, 70, 0x88, 0xc6, 0xfa, 0, 0, 0}; // the first eight pixels: 0 to 7
    wsmod_bc3_alpha(seven, alpha);
    CHECK(alpha[0] == 210 && alpha[1] == 70 && alpha[2] == 190 && alpha[7] == 90 && alpha[8] == 210);
    const uint8_t five[8] = {50, 100, 0x88, 0xc6, 0xfa, 0, 0, 0};
    wsmod_bc3_alpha(five, alpha);
    CHECK(alpha[0] == 50 && alpha[1] == 100 && alpha[2] == 60 && alpha[5] == 90 && alpha[6] == 0 && alpha[7] == 255);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_unpack();
    test_pack();
    test_alpha();
    return check_report();
}
