// sky_order.c - see sky_order.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_order.h"

#include <math.h>

/// Whether one is drawn before another as the numbers are.
///
/// @param a  One.
/// @param b  The other.
/// @return True if so.
static bool goes_before(const WSModSkyDrawn* a, const WSModSkyDrawn* b) {
    return a->layer != b->layer ? a->layer < b->layer : a->distance > b->distance;
}

/// Sorts who is drawn when twice, as it was and as it is to be, and gives the n-th of these the place of the n-th of
/// those. The last keeps its own numbers, and each before it is at least a little farther: equal ones would be drawn in
/// any order.
void wsmod_sky_order(WSModSkyDrawn* drawn, const size_t count) {
    if (count < 2 || count > WSMOD_SKY_MOST_DRAWN) {
        return;
    }
    size_t was[WSMOD_SKY_MOST_DRAWN];
    size_t wanted[WSMOD_SKY_MOST_DRAWN];
    for (size_t i = 0; i < count; i++) {
        size_t at = i;
        while (at > 0 && goes_before(&drawn[i], &drawn[was[at - 1]])) {
            was[at] = was[at - 1];
            at--;
        }
        was[at] = i;
    }
    for (size_t i = 0; i < count; i++) {
        size_t at = i;
        while (at > 0 && drawn[was[i]].rank < drawn[wanted[at - 1]].rank) {
            wanted[at] = wanted[at - 1];
            at--;
        }
        wanted[at] = was[i];
    }
    WSModSkyDrawn places[WSMOD_SKY_MOST_DRAWN];
    for (size_t i = 0; i < count; i++) {
        places[i] = drawn[was[i]];
    }
    for (size_t i = count - 1; i-- > 0;) {
        const float nearest = places[i + 1].distance;
        const float farther = nearest + fmaxf(fabsf(nearest) * 1e-5f, 1e-3f);
        if (places[i].layer == places[i + 1].layer) {
            places[i].distance = fmaxf(places[i].distance, farther);
        }
    }
    for (size_t i = 0; i < count; i++) {
        drawn[wanted[i]].layer = places[i].layer;
        drawn[wanted[i]].distance = places[i].distance;
    }
}
