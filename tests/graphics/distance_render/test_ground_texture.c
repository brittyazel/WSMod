// test_ground_texture.c - host unit tests of `distance_render`'s `ground_texture`, on textures made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/ground_texture.h"

#include <stdlib.h>
#include <string.h>

static uint8_t g_file[4096];
static uint8_t g_rgb[WSMOD_GROUND_TEXTURE_SIDE][WSMOD_GROUND_TEXTURE_SIDE][3];
static size_t g_bit; ///< Where the next bit goes.

/// Writes a number of 32 bits into the file's head.
///
/// @param at      Where.
/// @param number  It.
static void head(const size_t at, const uint32_t number) {
    memcpy(g_file + at, &number, sizeof number);
}

/// Adds bits.
///
/// @param bits  Text of 0 and 1.
static void add(const char* bits) {
    for (; *bits != '\0'; bits++) {
        g_file[g_bit / 8] |= (uint8_t)((*bits - '0') << (7 - g_bit % 8));
        g_bit++;
    }
}

/// Starts a texture of 32 x 16 pixels in two sizes, 8 and 16 bytes long, of which the larger comes last.
///
/// @return Its size in bytes.
static size_t begin() {
    memset(g_file, 0, sizeof g_file);
    head(0, 0x00474658);
    head(8, 32);
    head(12, 16);
    head(24, 2);
    head(32, 1);
    const uint8_t planes[12] = {50, 0, 0, 50, 0, 0, 50, 0, 0, 0, 1, 255}; // the last plane is one value
    memcpy(g_file + 40, planes, sizeof planes);
    head(56, 8);
    head(60, 16);
    g_bit = (size_t)(64 + 8) * 8;
    return 64 + 8 + 16;
}

/// Two groups by hand: the left one grey, brighter by 2 * 16 / 8, the right one with colour.
static void test_colors() {
    const size_t size = begin();
    // brightness: +2 (code 011, then 10) and no more (1010), then three blocks like it (+0: 00)
    add("01110" "1010" "00" "1010" "00" "1010" "00" "1010");
    add("00" "00" "00" "00"); // both colours: +0, no more
    add("00" "1010" "00" "1010" "00" "1010" "00" "1010");
    add("1110" "1000" "00"); // the first colour: +8 (code 1110, then 1000), 8 * 17 / 8 = 17
    add("110" "100" "00"); // the second: +4 (code 110, then 100), 4 * 17 / 8 = 8.5
    CHECK(wsmod_ground_texture_read(g_file, size, g_rgb));
    CHECK(g_rgb[0][0][0] == 132 && g_rgb[0][0][1] == 132 && g_rgb[0][0][2] == 132);
    // green is 8.5 above the rest, which is 132 - 8.5 / 2; blue is the rest - 17 / 2, red 17 more. The 32 x 16 pixels
    // are spread over the whole copy
    const uint8_t* right = g_rgb[127][127];
    CHECK(abs(right[0] - 136) <= 1 && abs(right[1] - 136) <= 1 && abs(right[2] - 119) <= 1);
    CHECK(g_rgb[60][62][0] == 132 && abs(g_rgb[60][66][2] - 119) <= 1);
}

/// Of a texture that is larger than the copy a smaller size is read: here the first of two, which is 8 bytes before the
/// other's 16.
static void test_smaller() {
    const size_t size = begin();
    head(8, 256);
    head(12, 32);
    memset(g_file + 72, 0xff, 16); // the full size makes no sense
    const uint8_t planes[12] = {50, 1, 77, 50, 1, 0, 50, 1, 0, 0, 1, 255}; // all are one value: nothing is read
    memcpy(g_file + 40, planes, sizeof planes);
    CHECK(wsmod_ground_texture_read(g_file, size, g_rgb) && g_rgb[5][5][0] == 77);
    g_file[41] = 0; // but the brightness: eight groups of four blocks, 6 bits the first and then 6
    g_bit = (size_t)64 * 8;
    add("01110" "1010" "00" "1010" "00" "1010" "00" "1010"); // only the first group is there
    CHECK(!wsmod_ground_texture_read(g_file, size, g_rgb));
    head(8, 256);
    head(12, 256);
    head(56, 200);
    head(60, 1);
    memset(g_file + 64, 0, 201);
    g_bit = (size_t)64 * 8;
    add("01110" "1010");
    for (int i = 1; i < 64 * 4; i++) {
        add("00" "1010");
    }
    CHECK(wsmod_ground_texture_read(g_file, 64 + 200 + 1, g_rgb) && g_rgb[127][127][0] == 132);
}

/// Other kinds, and files that end too soon, are refused.
static void test_refused() {
    const size_t size = begin();
    CHECK(!wsmod_ground_texture_read(g_file, 40, g_rgb));
    CHECK(!wsmod_ground_texture_read(g_file, size - 20, g_rgb));
    static const struct {
        size_t at;
        uint32_t number;
    } wrong[] = {{0, 1}, {8, 0}, {8, 1 << 20}, {24, 0}, {24, 99}, {32, 13}, {36, 1}, {60, 4000}};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        (void)begin();
        head(wrong[i].at, wrong[i].number);
        CHECK(!wsmod_ground_texture_read(g_file, size, g_rgb));
    }
    (void)begin();
    memset(g_file + 72, 0xff, 16); // codes that mean nothing
    CHECK(!wsmod_ground_texture_read(g_file, size, g_rgb));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_colors();
    test_smaller();
    test_refused();
    return check_report();
}
