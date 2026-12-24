// test_plant_outline.c - host unit tests of `foliage`'s `plant_outline`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/plant_outline.h"

#include <string.h>

/// Tells whether a point is at a place.
///
/// @param point  The point.
/// @param x      The place.
/// @param y      The place.
/// @param z      The place.
/// @return True if so.
static bool is_at(const float point[3], const float x, const float y, const float z) {
    return point[0] == x && point[1] == y && point[2] == z;
}

/// Runs the checks: a sheet gets a line down each side, a stalk one, and a model without height none.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    // with something else after each point, as in the game
    static const float SHEET[4][5] = {{-0.6f, 0, 0, 9, 9}, {0.6f, 0, 0, 9, 9}, {-0.7f, 1, 1, 9, 9}, {0.5f, 1, 1, 9, 9}};
    const WSModPlantOutline sheet = wsmod_plant_outline((const uint8_t*)SHEET, sizeof SHEET[0], 4);
    CHECK(sheet.count == 2);
    CHECK(is_at(sheet.tips[0], -0.7f, 1, 1) && is_at(sheet.roots[0], -0.6f, 0, 0));
    CHECK(is_at(sheet.tips[1], 0.5f, 1, 1) && is_at(sheet.roots[1], 0.6f, 0, 0));

    static const float STALK[5][3] = {{0, 0, 0}, {0, 0.5f, 0}, {0, 2, 0}, {0.1f, 1.9f, 0}, {0, 0.1f, 0}};
    const WSModPlantOutline stalk = wsmod_plant_outline((const uint8_t*)STALK, sizeof STALK[0], 5);
    CHECK(stalk.count == 1); // its top; not the point beside it
    CHECK(is_at(stalk.tips[0], 0, 2, 0) && is_at(stalk.roots[0], 0, 0.5f, 0)); // the bottom is its lowest quarter

    static const float STAR[6][3] = {{0, 0, 0}, {1, 1, 0}, {-1, 1, 0}, {0, 1, 1}, {0, 1, -1}, {0, 1, 0}};
    CHECK(wsmod_plant_outline((const uint8_t*)STAR, sizeof STAR[0], 6).count == WSMOD_PLANT_LINES);

    CHECK(wsmod_plant_outline((const uint8_t*)SHEET, sizeof SHEET[0], 2).count == 0); // flat
    CHECK(wsmod_plant_outline((const uint8_t*)SHEET, sizeof SHEET[0], 0).count == 0);
    return check_report();
}
