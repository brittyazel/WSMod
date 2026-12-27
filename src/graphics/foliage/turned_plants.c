// turned_plants.c - which plants turn how far (see turned_plants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "turned_plants.h"

#include <stddef.h>

/// Half around, in radians: to either side, that is any direction.
static constexpr float HALF_AROUND = 3.14159265f;
/// How far a plant that always has one angle may turn from it to either side, in radians: 10 degrees.
static constexpr float SMALL_TURN = 0.17453293f;

/// Tells whether a path has "curly" in it, whatever its case.
///
/// @param path  The path, in UTF-16, ended by a 0.
/// @return True if so.
static bool is_curl(const uint16_t* path) {
    static const char CURLY[] = "curly";
    for (; *path != 0; path++) {
        size_t same = 0;
        while (CURLY[same] != '\0' && (path[same] | 0x20) == CURLY[same]) {
            same++;
        }
        if (CURLY[same] == '\0') {
            return true;
        }
    }
    return false;
}

/// The table has the very same number twice for a plant with a single angle.
float wsmod_turned_plants_most(const uint16_t* path, const float from, const float to) {
    if (is_curl(path)) {
        return HALF_AROUND;
    }
    return from == to ? SMALL_TURN : 0.0f;
}
