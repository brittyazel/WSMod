// test_sky_order.c - what is drawn in front of what in a sky (src/features/sun_direction/sky_order.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/features/sun_direction/sky_order.h"

/// Whether the game would draw one before the other, with no tie.
///
/// @param a  One.
/// @param b  The other.
/// @return True if so.
static bool before(const WSModSkyDrawn* a, const WSModSkyDrawn* b) {
    return a->layer < b->layer || (a->layer == b->layer && a->distance > b->distance);
}

/// Checks the order of all, and that nothing went nearer than the nearest was.
///
/// @param drawn  The things.
/// @param count  How many.
static void check_ordered(WSModSkyDrawn* drawn, const size_t count) {
    float nearest = drawn[0].distance;
    for (size_t i = 0; i < count; i++) {
        nearest = drawn[i].distance < nearest ? drawn[i].distance : nearest;
    }
    wsmod_sky_order(drawn, count);
    for (size_t a = 0; a < count; a++) {
        CHECK(drawn[a].distance >= nearest);
        for (size_t b = 0; b < count; b++) {
            CHECK(drawn[a].rank >= drawn[b].rank || before(&drawn[a], &drawn[b]));
            CHECK(a == b || before(&drawn[a], &drawn[b]) || before(&drawn[b], &drawn[a]));
        }
    }
}

int main() {
    // as it was: the planet nearest, the outer ring in front of the moon
    WSModSkyDrawn mixed[] = {
            {WSMOD_SKY_RING, 2, 40.0f}, {WSMOD_SKY_PLANET, 2, 5.0f}, {WSMOD_SKY_NEAR_MOON, 2, 1900.0f},
            {WSMOD_SKY_OUTER_RING, 2, 50.0f}, {WSMOD_SKY_STARS, 2, 900.0f}, {WSMOD_SKY_RING, 2, 40.0f},
            {WSMOD_SKY_PLANET, 2, 5.0f},
        };
    check_ordered(mixed, sizeof mixed / sizeof mixed[0]);
    // all as far as each other
    WSModSkyDrawn tied[] = {
            {WSMOD_SKY_NEAR_MOON, 2, 0.0f}, {WSMOD_SKY_RING, 2, 0.0f}, {WSMOD_SKY_STARS, 2, 0.0f},
            {WSMOD_SKY_PLANET, 2, 0.0f},
        };
    check_ordered(tied, sizeof tied / sizeof tied[0]);
    CHECK(tied[0].distance == 0.0f);
    // in layers of their own
    WSModSkyDrawn layers[] = {
            {WSMOD_SKY_NEAR_MOON, 1, 3.0f}, {WSMOD_SKY_PLANET, 3, 7.0f}, {WSMOD_SKY_STARS, 2, 1.0f},
        };
    check_ordered(layers, sizeof layers / sizeof layers[0]);
    CHECK(layers[2].layer == 1 && layers[1].layer == 2 && layers[0].layer == 3);
    // one alone, and none, stay
    WSModSkyDrawn alone = {WSMOD_SKY_PLANET, 2, 5.0f};
    wsmod_sky_order(&alone, 1);
    wsmod_sky_order(nullptr, 0);
    CHECK(alone.layer == 2 && alone.distance == 5.0f);
    return check_report();
}
