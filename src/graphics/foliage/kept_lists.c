// kept_lists.c - the lists (see kept_lists.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_lists.h"

#include <stddef.h>

/// The roads, dirt paths, metal floors and plates of WorldLayer.tbl (build 16042) that have a plant set, in rising
/// order.
static const uint16_t ROAD_LAYERS[] = {
        59, 113, 198, 200, 212, 246, 247, 250, 304, 362, 451, 486,
        487, 488, 489, 491, 493, 499, 515, 539, 540, 553, 556, 557,
        559, 565, 570, 657, 666, 753, 805, 806, 807, 812, 964, 968,
        974, 1024, 1193, 1197, 1198, 1199, 1201, 1202, 1216, 1227, 1237,
    };

/// A plant set and the highest density it may have.
typedef struct {
    uint16_t id; ///< Its number in WorldClutter.tbl.
    uint8_t most_sixteenths; ///< In sixteenths of the game's (16: no more than the game's own).
} DensityCap;

/// The sets of solid things (WorldClutter.tbl, build 16042) that run into each other within 7 times the game's density,
/// in rising order. How they were found (2026-12-23): every model was measured (a solid's triangles share their edges,
/// a leaf's are mostly open) and the solid and doubtful ones looked at. Of a set that is at least half solid things,
/// the cap is the density at which half of these stand closer to another than three quarters of their two radii, by the
/// formula for things scattered at random, which is how the game places them (checked by scattering them). Many are
/// past that in the game already. Sets of mostly leaves with a few stones between them have no cap, for the leaves.
static const DensityCap SET_CAPS[] = {
        {15, 16}, {18, 16}, {20, 21}, {35, 16}, {36, 16}, {44, 16}, {52, 16}, {57, 16}, {62, 16},
        {63, 16}, {69, 24}, {78, 16}, {80, 16}, {82, 16}, {88, 35}, {91, 16}, {98, 16}, {99, 16},
        {101, 16}, {102, 16}, {103, 16}, {122, 44}, {124, 16}, {126, 58}, {128, 30}, {129, 45}, {131, 16},
        {132, 16}, {133, 70}, {135, 40}, {136, 16}, {138, 18}, {142, 16}, {145, 16}, {146, 16}, {158, 16},
        {164, 16}, {174, 31}, {178, 36}, {182, 16}, {186, 16}, {190, 16}, {198, 16}, {203, 16}, {204, 18},
        {205, 20}, {211, 16}, {215, 20}, {221, 16}, {222, 38}, {223, 57}, {232, 16}, {233, 16}, {237, 20},
        {238, 21}, {241, 108}, {244, 16}, {246, 16}, {247, 16}, {256, 16}, {261, 16}, {272, 16}, {273, 16},
        {276, 16}, {277, 16}, {278, 19}, {280, 22}, {281, 16}, {282, 16}, {283, 16}, {293, 16}, {302, 16},
        {303, 16}, {305, 29}, {317, 87}, {323, 16}, {325, 16}, {327, 16}, {328, 19}, {329, 29}, {336, 16},
        {337, 16}, {338, 16}, {343, 30}, {344, 16}, {346, 16}, {352, 31}, {355, 22}, {357, 41}, {358, 16},
        {359, 16}, {373, 16}, {375, 16}, {380, 16}, {383, 16}, {387, 17}, {394, 16}, {395, 16}, {399, 16},
        {400, 16}, {401, 16}, {405, 16}, {408, 16}, {411, 16}, {412, 41}, {413, 16}, {417, 16}, {418, 16},
        {423, 54}, {425, 32}, {427, 16}, {430, 95}, {432, 16}, {434, 16}, {438, 16}, {439, 42}, {441, 16},
        {449, 16}, {451, 16}, {456, 30}, {457, 16}, {464, 16}, {468, 16}, {469, 16}, {485, 89}, {486, 16},
        {489, 16}, {490, 16}, {506, 16}, {508, 16}, {510, 17}, {511, 16}, {518, 16}, {522, 39}, {523, 16},
        {524, 16}, {539, 16}, {540, 16}, {541, 16}, {542, 16},
    };

/// Halves the list until the number is found or nothing is left.
bool wsmod_kept_road(const uint32_t layer_id) {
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

/// As wsmod_kept_road, in SET_CAPS.
uint32_t wsmod_kept_set_most(const uint32_t set_id) {
    size_t first = 0;
    size_t end = sizeof SET_CAPS / sizeof SET_CAPS[0];
    while (first < end) {
        const size_t middle = first + (end - first) / 2;
        if (SET_CAPS[middle].id == set_id) {
            return SET_CAPS[middle].most_sixteenths;
        }
        if (SET_CAPS[middle].id < set_id) {
            first = middle + 1;
        }
        else {
            end = middle;
        }
    }
    return WSMOD_KEPT_NO_CAP;
}
