// test_land_pictures.c - host unit tests of `distance_render`'s `land_pictures`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/bc1.h"
#include "graphics/distance_render/land_pictures.h"

#include <stddef.h>
#include <string.h>

static WSModLandGround g_ground;
static WSModSquarePictures g_square;
static WSModLayerPictures g_layer;

/// Each smaller size of the heights is the middle of four of the one before, down to a single one.
static void test_heights() {
    for (size_t y = 0; y < WSMOD_LAND_HEIGHTS; y++) {
        for (size_t x = 0; x < WSMOD_LAND_HEIGHTS; x++) {
            g_ground.heights[y][x] = (uint16_t)(1000 + 8 * x + 16 * y);
        }
    }
    wsmod_square_pictures(&g_ground, &g_square);
    const uint16_t* size = g_square.heights;
    size_t side = WSMOD_LAND_HEIGHTS;
    size_t step = 1;
    for (size_t i = 0; i < WSMOD_HEIGHT_SIZES; i++) {
        const size_t last = side - 1;
        const size_t middle = 4 * (step - 1); // of `step` heights, 8 apart
        CHECK(size[0] == 1000 + middle + 2 * middle);
        CHECK(size[last * side + last] == 1000 + 24 * last * step + middle + 2 * middle);
        size += side * side;
        side /= 2;
        step *= 2;
    }
    CHECK(side == 0 && size <= g_square.heights + sizeof g_square.heights / sizeof g_square.heights[0]);
}

/// The color of a block's first pixel.
///
/// @param blocks  The blocks.
/// @param block   Which one.
/// @param rgb     Receives it.
static void first_pixel(const uint8_t* blocks, const size_t block, uint8_t rgb[3]) {
    uint8_t pixels[16][3];
    wsmod_bc1_unpack(blocks + block * WSMOD_BC1_BLOCK_BYTES, false, pixels);
    memcpy(rgb, pixels[0], 3);
}

/// Shares and tints keep their place in each size: the north half is red, the south-east quarter blue.
static void test_packed() {
    for (size_t y = 0; y < WSMOD_LAND_PIXELS; y++) {
        for (size_t x = 0; x < WSMOD_LAND_PIXELS; x++) {
            const bool north = y < WSMOD_LAND_PIXELS / 2;
            const bool east = x >= WSMOD_LAND_PIXELS / 2;
            const uint8_t color[3] = {north ? 255 : 0, 0, !north && east ? 255 : 0};
            memcpy(g_ground.shares[y][x], color, sizeof color);
            memcpy(g_ground.tint[y][x], color, sizeof color);
        }
    }
    wsmod_square_pictures(&g_ground, &g_square);
    const uint8_t* const pictures[2] = {g_square.shares, g_square.tint};
    const size_t sizes[2] = {WSMOD_SHARE_SIZES, WSMOD_TINT_SIZES};
    for (size_t picture = 0; picture < 2; picture++) {
        const uint8_t* size = pictures[picture];
        for (size_t i = 0; i < sizes[picture]; i++) {
            const size_t blocks = ((size_t)WSMOD_LAND_PIXELS >> i) / 4;
            uint8_t north[3];
            first_pixel(size, 0, north);
            CHECK(north[0] == 255 && north[1] == 0 && north[2] == 0);
            if (blocks > 1) {
                uint8_t west[3];
                uint8_t east[3];
                first_pixel(size, blocks * (blocks - 1), west);
                first_pixel(size, blocks * blocks - 1, east);
                CHECK(west[0] == 0 && west[2] == 0 && east[0] == 0 && east[2] == 255);
            }
            size += blocks * blocks * WSMOD_BC1_BLOCK_BYTES;
        }
    }
}

/// A ground texture's smaller sizes, down to 4 pixels: the middle of each four, every channel by itself.
static void test_layer() {
    for (size_t i = 0; i < (size_t)WSMOD_GROUND_LAYER_SIDE * WSMOD_GROUND_LAYER_SIDE; i++) {
        const uint8_t pixel[4] = {i % 2 ? 200 : 100, (uint8_t)(i / WSMOD_GROUND_LAYER_SIDE), 7, 32};
        memcpy(g_layer.pixels[i], pixel, sizeof pixel);
    }
    wsmod_layer_pictures(&g_layer);
    size_t at = 0;
    size_t side = WSMOD_GROUND_LAYER_SIDE;
    for (size_t i = 0; i < WSMOD_LAYER_SIZES; i++) {
        const uint8_t* first = g_layer.pixels[at];
        const uint8_t* last = g_layer.pixels[at + side * side - 1];
        CHECK(first[2] == 7 && first[3] == 32 && last[2] == 7 && last[3] == 32);
        CHECK(i == 0 || (first[0] == 150 && last[0] == 150));
        CHECK(first[1] < 20 && last[1] > 107); // north stays north
        at += side * side;
        side /= 2;
    }
    CHECK(side == 2 && at <= sizeof g_layer.pixels / sizeof g_layer.pixels[0]);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_heights();
    test_packed();
    test_layer();
    return check_report();
}
