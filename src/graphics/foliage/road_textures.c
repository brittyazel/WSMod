// road_textures.c - the list (see road_textures.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "road_textures.h"

#include <stddef.h>

/// The roads, dirt paths, metal floors and plates of WorldLayer.tbl (build 16042) that have a plant set, in rising
/// order.
static const uint16_t ROAD_LAYERS[] = {
        59, 113, 198, 200, 212, 246, 247, 250, 304, 362, 451, 486,
        487, 488, 489, 491, 493, 499, 515, 539, 540, 553, 556, 557,
        559, 565, 570, 657, 666, 753, 805, 806, 807, 812, 964, 968,
        974, 1024, 1193, 1197, 1198, 1199, 1201, 1202, 1216, 1227, 1237,
    };

/// Halves the list until the number is found or nothing is left.
bool wsmod_road_texture(const uint32_t layer_id) {
    size_t first = 0;
    size_t end = sizeof ROAD_LAYERS / sizeof ROAD_LAYERS[0];
    while (first < end) {
        const size_t middle = first + (end - first) / 2;
        if (ROAD_LAYERS[middle] == layer_id) {
            return true;
        }
        if (ROAD_LAYERS[middle] < layer_id) {
            first = middle + 1;
        }
        else {
            end = middle;
        }
    }
    return false;
}
