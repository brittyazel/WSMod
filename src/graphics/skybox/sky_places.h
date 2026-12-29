// sky_places - where each thing in a sky goes at an hour, and how solid and how near it is
//
// Once the game has worked a sky out, its suns, moons, planets, rings, nebulas, and stars (game/sky_things) are put on
// their circles (orbit.h): most get other angles, and what those cannot say a matrix (model_matrices.h). Every call is
// on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_PLACES_H
#define WSMOD_SKY_PLACES_H

#include <stdint.h>

/// Call to know whether a sky has a sun.
///
/// @param sky  The sky.
/// @return True if so.
[[nodiscard]] bool wsmod_sky_places_has_sun(const uint8_t* sky);

/// Call once the game has worked out a sky that has one.
///
/// @param sky         The sky.
/// @param hour        The world's hour, 0 to 24.
/// @param inner_hour  Where on its circle the inner ring is, in hours.
void wsmod_sky_places_put(uint8_t* sky, float hour, float inner_hour);

/// Call for a sky that is left alone: gives its models back what the game sets only as it loads them.
///
/// @param sky  The sky.
void wsmod_sky_places_give_back(const uint8_t* sky);

#endif
