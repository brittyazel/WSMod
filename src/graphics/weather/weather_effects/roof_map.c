// roof_map.c - see roof_map.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "roof_map.h"

#include <math.h>
#include <string.h>

/// How many meters a spot is across, and from the middle to the map's side.
static constexpr float TEXEL_M = (float)WSMOD_ROOF_ACROSS_M / WSMOD_ROOF_TEXELS;
static constexpr float HALF_M = (float)WSMOD_ROOF_ACROSS_M / 2.0f;

/// A place by the line that rain falls through it on.
typedef struct {
    float x; ///< Where the line is on the map, in spots.
    float z;
    float y; ///< How high the place is, from the middle.
} Spot;

/// Finds the spot of a place.
///
/// @param map    The map.
/// @param place  The place, in the world.
/// @return It.
static Spot spot_of(const WSModRoofMap* map, const float place[3]) {
    const float y = place[1] - map->middle[1];
    // rain goes on by slant for each meter it falls, so this stays the same along its way
    const float x = place[0] - map->middle[0] + map->slant[0] * y;
    const float z = place[2] - map->middle[2] + map->slant[1] * y;
    const Spot spot = {.x = (x + HALF_M) / TEXEL_M, .z = (z + HALF_M) / TEXEL_M, .y = y};
    return spot;
}

/// Every spot has nothing.
void wsmod_roof_map_start(WSModRoofMap* map, const float middle[3], const float slant[2]) {
    memcpy(map->middle, middle, sizeof map->middle);
    memcpy(map->slant, slant, sizeof map->slant);
    for (size_t i = 0; i < sizeof map->heights / sizeof map->heights[0]; i++) {
        map->heights[i] = WSMOD_NO_ROOF;
    }
}

/// Wider by how far rain moves on its way through the box.
void wsmod_roof_map_box(const WSModRoofMap* map, float least[3], float most[3]) {
    for (size_t i = 0; i < 2; i++) {
        const size_t axis = i * 2; // x, then z
        const float aslant = fabsf(map->slant[i]) * fmaxf(WSMOD_ROOF_BELOW_M, WSMOD_ROOF_ABOVE_M);
        least[axis] = map->middle[axis] - HALF_M - aslant;
        most[axis] = map->middle[axis] + HALF_M + aslant;
    }
    least[1] = map->middle[1] - WSMOD_ROOF_BELOW_M;
    most[1] = map->middle[1] + WSMOD_ROOF_ABOVE_M;
}

/// The first spot whose middle is not before a place, on the map.
///
/// @param at  The place, in spots.
/// @return Its number; WSMOD_ROOF_TEXELS if it is past the last.
static int first_from(const float at) {
    const float number = ceilf(at - 0.5f);
    return (int)fminf(fmaxf(number, 0.0f), (float)WSMOD_ROOF_TEXELS);
}

/// Goes through the spots whose middle is in the triangle, row by row.
void wsmod_roof_map_triangle(void* map, const float points[3][3]) {
    WSModRoofMap* roofs = map;
    Spot corners[3];
    for (size_t i = 0; i < 3; i++) {
        corners[i] = spot_of(roofs, points[i]);
    }
    const float highest = fmaxf(fmaxf(corners[0].y, corners[1].y), corners[2].y);
    if (highest < -WSMOD_ROOF_BELOW_M || highest > WSMOD_ROOF_ABOVE_M) {
        return;
    }
    const Spot* a = &corners[0];
    const Spot* b = &corners[1];
    const Spot* c = &corners[2];
    const float area = (b->x - a->x) * (c->z - a->z) - (c->x - a->x) * (b->z - a->z);
    if (!(fabsf(area) > 1.0e-6f)) {
        return; // it stands along the rain's way, or is no triangle
    }
    const int first_column = first_from(fminf(fminf(a->x, b->x), c->x));
    const int end_column = first_from(fmaxf(fmaxf(a->x, b->x), c->x));
    const int first_row = first_from(fminf(fminf(a->z, b->z), c->z));
    const int end_row = first_from(fmaxf(fmaxf(a->z, b->z), c->z));
    for (int row = first_row; row < end_row; row++) {
        const float z = (float)row + 0.5f;
        for (int column = first_column; column < end_column; column++) {
            const float x = (float)column + 0.5f;
            const float of_b = ((x - a->x) * (c->z - a->z) - (c->x - a->x) * (z - a->z)) / area;
            const float of_c = ((b->x - a->x) * (z - a->z) - (x - a->x) * (b->z - a->z)) / area;
            const bool inside = of_b >= 0.0f && of_c >= 0.0f && of_b + of_c <= 1.0f;
            if (!inside) {
                continue;
            }
            const float height = a->y + (b->y - a->y) * of_b + (c->y - a->y) * of_c;
            float* there = &roofs->heights[(size_t)row * WSMOD_ROOF_TEXELS + (size_t)column];
            if (height > *there) {
                *there = height;
            }
        }
    }
}

/// The spot it is on.
float wsmod_roof_map_height(const WSModRoofMap* map, const float place[3]) {
    const Spot spot = spot_of(map, place);
    const bool on_map = spot.x >= 0.0f && spot.z >= 0.0f && spot.x < (float)WSMOD_ROOF_TEXELS &&
        spot.z < (float)WSMOD_ROOF_TEXELS;
    if (!on_map) {
        return WSMOD_NO_ROOF;
    }
    return map->heights[(size_t)spot.z * WSMOD_ROOF_TEXELS + (size_t)spot.x];
}
