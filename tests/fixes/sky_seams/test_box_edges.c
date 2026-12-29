// test_box_edges.c - the edges of a painted sky's points and pictures (src/fixes/sky_seams/box_edges.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "fixes/sky_seams/box_edges.h"

#include <stdlib.h>
#include <string.h>

enum { SIDE = WSMOD_BOX_SIDE, BYTES = SIDE * SIDE * 4 };

static uint8_t g_painting[BYTES]; ///< As it was painted.
static uint8_t g_pixels[BYTES];

/// Where a pixel is.
///
/// @param pixels  The picture.
/// @param x       The pixel.
/// @param y       The same.
/// @return It.
static uint8_t* pixel_at(uint8_t* pixels, const int x, const int y) {
    return pixels + (y * SIDE + x) * 4;
}

/// Whether a pixel is one of the outermost.
///
/// @param x  The pixel.
/// @param y  The same.
/// @return True if so.
static bool outermost(const int x, const int y) {
    return x == 0 || y == 0 || x == SIDE - 1 || y == SIDE - 1;
}

/// The points at a picture's edges go to the middle of its outermost pixels, no others move, and nothing else changes.
static void test_points() {
    // where they are, in 16-bit floats, and where they should be: pixels from the start 1.03, 1.375, 0.4, 0, 3.25,
    // 16.4, 2.86; from the end 1.5, 1.75, 0.25, 0, 3.25, 3; and what no picture's place is: past the end, and less than
    // nothing
    static const uint16_t PLACES[][2] = {
            {0x1822, 0x1400}, {0x1980, 0x1400}, {0x1266, 0x1400}, {0x0000, 0x1400}, {0x1e80, 0x1e80}, {0x2833, 0x2833},
            {0x1dbb, 0x1400},
            {0x3bfa, 0x3bfe}, {0x3bf9, 0x3bfe}, {0x3bff, 0x3bfe}, {0x3c00, 0x3bfe}, {0x3bf3, 0x3bf3}, {0x3bf4, 0x3bfe},
            {0x3c01, 0x3c01}, {0x9400, 0x9400},
        };
    enum { COUNT = sizeof PLACES / sizeof PLACES[0] };
    for (size_t k = 0; k < 2; k++) {
        // across, then down
        uint8_t points[COUNT][WSMOD_BOX_POINT_BYTES];
        memset(points, 0x31, sizeof points); // 0x3131 is well inside
        for (size_t i = 0; i < COUNT; i++) {
            memcpy(points[i] + 12 + 2 * k, &PLACES[i][0], sizeof PLACES[i][0]);
        }
        CHECK(wsmod_box_edges_points(points[0], COUNT) == 10);
        for (size_t i = 0; i < COUNT; i++) {
            uint8_t wanted[WSMOD_BOX_POINT_BYTES];
            memset(wanted, 0x31, sizeof wanted);
            memcpy(wanted + 12 + 2 * k, &PLACES[i][1], sizeof PLACES[i][1]);
            CHECK(memcmp(points[i], wanted, sizeof wanted) == 0);
        }
        CHECK(wsmod_box_edges_points(points[0], COUNT) == 0); // once is enough
    }
}

/// A painting with slopes and a hard line, whose outermost pixels are off by a color of their own and here and there
/// wrong altogether: they come back to what was painted, and no other pixel changes.
static void test_picture() {
    for (int y = 0; y < SIDE; y++) {
        for (int x = 0; x < SIDE; x++) {
            uint8_t* pixel = pixel_at(g_painting, x, y);
            pixel[0] = (uint8_t)(60 + x / 8 + y / 16);
            pixel[1] = (uint8_t)(200 - y / 8);
            pixel[2] = (uint8_t)(x + y > 700 ? 180 : 90); // a cloud's outline, aslant over the edges
            pixel[3] = (uint8_t)(x ^ y);
        }
    }
    memcpy(g_pixels, g_painting, sizeof g_pixels);
    for (int y = 0; y < SIDE; y++) {
        for (int x = 0; x < SIDE; x++) {
            if (outermost(x, y)) {
                uint8_t* pixel = pixel_at(g_pixels, x, y);
                pixel[0] = (uint8_t)(pixel[0] + 5);
                pixel[1] = (uint8_t)(pixel[1] - 4);
                pixel[1] = (uint8_t)((x + y) % 100 == 50 ? 20 : pixel[1]);
            }
        }
    }
    wsmod_box_edges_picture(g_pixels);
    int most[3] = {};
    bool others_kept = true;
    for (int y = 0; y < SIDE; y++) {
        for (int x = 0; x < SIDE; x++) {
            const uint8_t* now = pixel_at(g_pixels, x, y);
            const uint8_t* painted = pixel_at(g_painting, x, y);
            others_kept = others_kept && now[3] == painted[3];
            for (int k = 0; k < 3; k++) {
                const int off = abs(now[k] - painted[k]);
                if (!outermost(x, y)) {
                    others_kept = others_kept && off == 0;
                }
                // beside the outline the outermost pixel is on one side of it and the next on the other
                else if ((k != 2 || abs(x + y - 700) > 20) && off > most[k]) {
                    most[k] = off;
                }
            }
        }
    }
    CHECK(others_kept);
    CHECK(most[0] <= 2 && most[1] <= 4 && most[2] <= 2);
}

int main() {
    test_points();
    test_picture();
    return check_report();
}
