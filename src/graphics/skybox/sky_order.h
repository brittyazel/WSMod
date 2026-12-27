// sky_order - which of a sky's things is drawn in front of which
//
// The game draws what is seen through from the farthest to the nearest, but all of a sky's models lie round the viewer:
// how far they are says nothing, and a planet came out in front of the ring round Nexus. Here the places in that order
// that some of them have are dealt out again among the same ones by what they are. What is not among them (clouds,
// haze) keeps its place. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_ORDER_H
#define WSMOD_SKY_ORDER_H

#include <stddef.h>
#include <stdint.h>

/// How near a thing is, from the farthest.
typedef enum {
    WSMOD_SKY_STARS,
    WSMOD_SKY_PLANET_GLOW,
    WSMOD_SKY_PLANET,
    WSMOD_SKY_RING, ///< The one that the moon is in.
    WSMOD_SKY_MOON_FLAMES,
    WSMOD_SKY_MOON_IN_RING,
    WSMOD_SKY_INNER_RING,
} WSModSkyRank;

/// One thing to be drawn, with the two numbers the game sorts by: the lower layer first, and in one the farther first.
typedef struct {
    WSModSkyRank rank;
    uint32_t layer;
    float distance;
} WSModSkyDrawn;

/// Call before the game sorts them. Those of one rank stay in the order they would have had.
///
/// @param drawn  The things; their layers and distances are changed.
/// @param count  How many, WSMOD_SKY_MOST_DRAWN at most (more are left as they are).
void wsmod_sky_order(WSModSkyDrawn* drawn, size_t count);

constexpr size_t WSMOD_SKY_MOST_DRAWN = 64;

#endif
