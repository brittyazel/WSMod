// place_number - a random-looking number that a plant gets from its place, so that it is the same each time it grows
//
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_PLACE_NUMBER_H
#define WSMOD_FOLIAGE_PLACE_NUMBER_H

#include <stdint.h>
#include <string.h>

/// What a plant's number is for: the numbers for different things have nothing to do with each other.
typedef enum {
    WSMOD_PLACE_NUMBER_LEAN = 0,
    WSMOD_PLACE_NUMBER_TURN = 1,
} WSModPlaceNumber;

/// Call to make a number from a place: the same for the same place, and without a pattern from one to the next.
///
/// @param position  The place.
/// @param use       What it is for.
/// @return A number from -1 to 1.
[[nodiscard]] static inline float wsmod_place_number(const float position[3], const WSModPlaceNumber use) {
    uint32_t x;
    uint32_t z;
    memcpy(&x, &position[0], sizeof x);
    memcpy(&z, &position[2], sizeof z);
    uint32_t mixed = (x * 0x9e3779b1u ^ z * 0x85ebca77u) + (uint32_t)use * 0x9e3779b9u;
    mixed ^= mixed >> 15;
    mixed *= 0x2c1b3c6du;
    mixed ^= mixed >> 12;
    mixed *= 0x297a2d39u;
    mixed ^= mixed >> 15;
    return (float)(mixed & 0xffff) / 32767.5f - 1.0f;
}

#endif
