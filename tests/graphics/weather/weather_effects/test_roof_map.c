// test_roof_map.c - host unit tests of `weather`'s `roof_map`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/roof_map.h"

#include <math.h>

static const float MIDDLE[3] = {4450.0f, -840.0f, -2170.0f};
static const float STRAIGHT[2] = {0.0f, 0.0f};
static WSModRoofMap g_map; ///< 256 KB: not for the stack.

/// Puts a level roof on the map: a square of two triangles.
///
/// @param x       Its middle, from the map's.
/// @param height  How high it is over that.
/// @param z       And z.
/// @param half    Half of how wide it is.
static void add_roof(const float x, const float height, const float z, const float half) {
    const float y = MIDDLE[1] + height;
    const float west = MIDDLE[0] + x - half;
    const float east = MIDDLE[0] + x + half;
    const float north = MIDDLE[2] + z - half;
    const float south = MIDDLE[2] + z + half;
    // one against the clock and one with it: which side is the front does not matter
    const float first[3][3] = {{west, y, north}, {east, y, north}, {west, y, south}};
    const float second[3][3] = {{east, y, south}, {east, y, north}, {west, y, south}};
    wsmod_roof_map_triangle(&g_map, first);
    wsmod_roof_map_triangle(&g_map, second);
}

/// How high it is over a place.
///
/// @param x  The place, from the map's middle.
/// @param y  Its height.
/// @param z  And z.
/// @return As the map has it.
static float over(const float x, const float y, const float z) {
    const float place[3] = {MIDDLE[0] + x, MIDDLE[1] + y, MIDDLE[2] + z};
    return wsmod_roof_map_height(&g_map, place);
}

/// Under a roof it is dry, beside it is not, and the highest of two counts whichever comes first.
static void test_roof() {
    wsmod_roof_map_start(&g_map, MIDDLE, STRAIGHT);
    CHECK(over(0.0f, 0.0f, 0.0f) == WSMOD_NO_ROOF);
    add_roof(5.0f, 3.0f, -4.0f, 2.0f);
    CHECK(near(over(5.0f, 0.0f, -4.0f), 3.0f, 1e-3f) && near(over(6.8f, 1.0f, -5.8f), 3.0f, 1e-3f));
    CHECK(over(7.3f, 0.0f, -4.0f) == WSMOD_NO_ROOF && over(5.0f, 0.0f, -1.7f) == WSMOD_NO_ROOF);
    add_roof(5.0f, 8.0f, -4.0f, 1.0f);
    add_roof(5.0f, 1.0f, -4.0f, 1.5f);
    CHECK(near(over(5.0f, 0.0f, -4.0f), 8.0f, 1e-3f) && near(over(6.5f, 0.0f, -4.0f), 3.0f, 1e-3f));
}

/// No gap where two triangles meet, and a sloped roof is as high as it is at each spot.
static void test_whole() {
    wsmod_roof_map_start(&g_map, MIDDLE, STRAIGHT);
    add_roof(0.0f, 4.0f, 0.0f, 10.0f);
    for (float x = -9.8f; x < 9.8f; x += 0.13f) {
        for (float z = -9.8f; z < 9.8f; z += 0.17f) {
            CHECK(near(over(x, 0.0f, z), 4.0f, 1e-3f));
        }
    }
    wsmod_roof_map_start(&g_map, MIDDLE, STRAIGHT);
    const float slope[3][3] = {
            {MIDDLE[0] - 10.0f, MIDDLE[1], MIDDLE[2] - 10.0f}, {MIDDLE[0] + 10.0f, MIDDLE[1] + 10.0f, MIDDLE[2] - 10.0f},
            {MIDDLE[0] - 10.0f, MIDDLE[1], MIDDLE[2] + 10.0f},
        };
    wsmod_roof_map_triangle(&g_map, slope);
    CHECK(near(over(-5.0f, 0.0f, -6.0f), 2.5f, 0.1f) && near(over(2.0f, 0.0f, -8.0f), 6.0f, 0.1f));
}

/// Rain that comes aslant falls in under the windward side of a roof, and its lee is dry past the roof.
static void test_slant() {
    const float slant[2] = {0.5f, 0.0f}; // to the east
    wsmod_roof_map_start(&g_map, MIDDLE, slant);
    add_roof(0.0f, 4.0f, 0.0f, 3.0f);
    CHECK(near(over(0.0f, 3.5f, 0.0f), 4.0f, 0.01f));
    CHECK(over(-2.5f, 0.0f, 0.0f) == WSMOD_NO_ROOF); // under the roof, but the rain gets there: it falls 2 m to the east
    CHECK(near(over(4.5f, 0.0f, 0.0f), 4.0f, 0.01f)); // outside, but in its lee
    CHECK(over(5.5f, 0.0f, 0.0f) == WSMOD_NO_ROOF);
}

/// What is far away, far up, upright, or no triangle does no harm, and off the map there is nothing.
static void test_edges() {
    wsmod_roof_map_start(&g_map, MIDDLE, STRAIGHT);
    add_roof(500.0f, 3.0f, 0.0f, 5.0f);
    add_roof(0.0f, 300.0f, 0.0f, 5.0f);
    add_roof(-32.0f, 3.0f, 32.0f, 2.0f); // half over the side
    const float wall[3][3] = {
            {MIDDLE[0], MIDDLE[1], MIDDLE[2]}, {MIDDLE[0], MIDDLE[1] + 5.0f, MIDDLE[2]},
            {MIDDLE[0] + 4.0f, MIDDLE[1], MIDDLE[2]},
        };
    wsmod_roof_map_triangle(&g_map, wall);
    const float broken[3][3] = {{NAN, 0.0f, 0.0f}, {MIDDLE[0], MIDDLE[1], MIDDLE[2]}, {INFINITY, 1.0f, 2.0f}};
    wsmod_roof_map_triangle(&g_map, broken);
    CHECK(over(0.0f, 0.0f, 0.0f) == WSMOD_NO_ROOF);
    CHECK(near(over(-31.0f, 0.0f, 31.0f), 3.0f, 1e-3f));
    CHECK(over(-33.0f, 0.0f, 31.0f) == WSMOD_NO_ROOF && over(40.0f, 0.0f, 0.0f) == WSMOD_NO_ROOF);
}

/// The box holds all whose rain can fall on the map.
static void test_box() {
    const float slant[2] = {0.2f, -0.1f};
    wsmod_roof_map_start(&g_map, MIDDLE, slant);
    float least[3];
    float most[3];
    wsmod_roof_map_box(&g_map, least, most);
    CHECK(near(most[0] - MIDDLE[0], 32.0f + 16.0f, 0.01f) && near(MIDDLE[2] - least[2], 32.0f + 8.0f, 0.01f));
    CHECK(least[1] < MIDDLE[1] && most[1] > MIDDLE[1]);
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_roof();
    test_whole();
    test_slant();
    test_edges();
    test_box();
    return check_report();
}
