// roof_map - what lies highest over each spot around a place, seen from where the rain comes from. Pure C
// (host-testable).
//
// Rain falls aslant, but all of it one way. So spots are told apart by the line along which rain falls through them: all
// places on one line have the same spot, and what is highest on a line keeps the rain from everything below it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_ROOF_MAP_H
#define WSMOD_WEATHER_ROOF_MAP_H

#include "rain_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// A map.
typedef struct {
    float middle[3]; ///< The place, in the world.
    float slant[2]; ///< How far rain moves along x and z while it falls a meter, in meters.
    /// How high it is at each spot, in meters from the middle: rows along x, from the least x and z on. WSMOD_NO_ROOF
    /// where there is nothing.
    float heights[WSMOD_ROOF_TEXELS * WSMOD_ROOF_TEXELS];
} WSModRoofMap;

/// Where there is nothing.
constexpr float WSMOD_NO_ROOF = -1.0e6f;

/// How far below and above the middle something may be to count, in meters.
constexpr float WSMOD_ROOF_BELOW_M = 40.0f;
constexpr float WSMOD_ROOF_ABOVE_M = 80.0f;

/// Call to start a map anew, with nothing on it.
///
/// @param map     The map.
/// @param middle  The place, in the world.
/// @param slant   How far rain moves along x and z while it falls a meter.
void wsmod_roof_map_start(WSModRoofMap* map, const float middle[3], const float slant[2]);

/// Call to learn which part of the world a map is of.
///
/// @param map    The map.
/// @param least  Receives the smallest corner of a box around it.
/// @param most   Receives the largest.
void wsmod_roof_map_box(const WSModRoofMap* map, float least[3], float most[3]);

/// Call for each triangle of what is solid.
///
/// @param map     The map (a WSModRoofMap).
/// @param points  The triangle's corners, in the world.
void wsmod_roof_map_triangle(void* map, const float points[3][3]);

/// Call to learn how high it is over a place, as rain.hlsl looks it up.
///
/// @param map    The map.
/// @param place  The place, in the world.
/// @return How far the highest thing on the rain's way to the place is above the middle, in meters; WSMOD_NO_ROOF if
///         there is none, or the place is not on the map.
[[nodiscard]] float wsmod_roof_map_height(const WSModRoofMap* map, const float place[3]);

#endif
