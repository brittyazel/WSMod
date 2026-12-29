// kept_lists.c - the lists (see kept_lists.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_lists.h"

#include <stddef.h>

/// The roads, dirt paths, metal floors, and plates of WorldLayer.tbl (build 16042) that have a plant set, in rising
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

/// The sets (WorldClutter.tbl, build 16042) that hide the ground within 7 times the game's density, in rising order.
/// How they were found (2026-12-26): of every model the surface of its leaves was measured, without the holes in their
/// textures, and with the density, the weights, and the sizes of a set that gives the square meters of leaf on one of
/// ground. The cap is where these are 4.5. That is Algoroc's tall grass (set 160) at twice the game's density, which in
/// the game looks as full as at three times.
static const DensityCap FULL_SETS[] = {
        {2, 60}, {4, 73}, {14, 36}, {18, 98}, {21, 54}, {22, 44}, {23, 16}, {27, 16}, {29, 93}, {32, 67}, {36, 100},
        {39, 35}, {40, 51}, {41, 84}, {42, 53}, {43, 22}, {44, 100}, {49, 38}, {50, 67}, {52, 66}, {56, 16}, {57, 87},
        {59, 67}, {60, 16}, {61, 16}, {62, 69}, {63, 73}, {64, 73}, {67, 94}, {68, 90}, {72, 30}, {73, 38}, {75, 70},
        {76, 21}, {77, 69}, {80, 77}, {82, 16}, {84, 17}, {89, 104}, {90, 107}, {91, 59}, {95, 105}, {99, 74},
        {100, 40}, {101, 55}, {102, 29}, {103, 39}, {106, 40}, {107, 24}, {109, 26}, {110, 16}, {111, 17}, {112, 36},
        {118, 88}, {120, 35}, {121, 90}, {123, 26}, {124, 100}, {125, 56}, {127, 24}, {137, 22}, {139, 79}, {140, 99},
        {141, 34}, {142, 19}, {145, 20}, {146, 26}, {147, 79}, {148, 23}, {149, 47}, {150, 57}, {152, 62}, {155, 108},
        {157, 99}, {159, 16}, {160, 31}, {162, 83}, {163, 36}, {164, 59}, {165, 21}, {168, 20}, {169, 26}, {170, 25},
        {171, 33}, {172, 31}, {173, 70}, {175, 31}, {179, 16}, {182, 88}, {183, 32}, {184, 70}, {185, 47}, {186, 93},
        {188, 22}, {190, 103}, {191, 47}, {192, 23}, {193, 79}, {198, 76}, {200, 48}, {206, 16}, {207, 64}, {208, 33},
        {209, 62}, {211, 36}, {212, 36}, {213, 79}, {214, 80}, {216, 67}, {217, 42}, {218, 43}, {219, 24}, {221, 89},
        {224, 79}, {225, 74}, {226, 95}, {227, 16}, {228, 30}, {229, 31}, {230, 62}, {231, 86}, {232, 58}, {233, 50},
        {234, 48}, {235, 53}, {240, 31}, {242, 84}, {243, 71}, {244, 63}, {245, 91}, {246, 110}, {248, 19}, {249, 49},
        {250, 67}, {252, 101}, {253, 93}, {256, 65}, {257, 78}, {259, 16}, {260, 16}, {261, 55}, {262, 55}, {263, 51},
        {264, 75}, {265, 33}, {268, 47}, {269, 16}, {270, 57}, {272, 54}, {273, 110}, {274, 53}, {276, 27}, {277, 16},
        {278, 49}, {279, 58}, {281, 48}, {284, 80}, {285, 96}, {290, 105}, {291, 20}, {293, 108}, {295, 65},
        {296, 16}, {299, 64}, {301, 55}, {302, 32}, {303, 35}, {304, 20}, {307, 81}, {310, 35}, {311, 28}, {314, 16},
        {316, 28}, {318, 40}, {319, 37}, {320, 109}, {321, 24}, {322, 33}, {323, 110}, {324, 20}, {325, 44},
        {327, 16}, {328, 49}, {330, 22}, {332, 37}, {333, 79}, {334, 27}, {336, 108}, {337, 28}, {338, 43}, {339, 18},
        {340, 89}, {341, 83}, {342, 46}, {344, 89}, {346, 62}, {348, 91}, {358, 16}, {359, 76}, {360, 59}, {361, 68},
        {362, 91}, {363, 61}, {366, 25}, {367, 35}, {368, 41}, {369, 47}, {372, 19}, {374, 93}, {375, 26}, {378, 47},
        {379, 106}, {382, 107}, {383, 23}, {384, 73}, {385, 22}, {387, 80}, {388, 38}, {391, 93}, {394, 86},
        {395, 61}, {400, 37}, {401, 16}, {402, 26}, {403, 16}, {409, 91}, {410, 41}, {411, 101}, {413, 104},
        {414, 34}, {417, 57}, {418, 51}, {419, 42}, {420, 73}, {424, 53}, {434, 58}, {435, 16}, {436, 19}, {437, 16},
        {440, 60}, {441, 71}, {442, 28}, {444, 73}, {445, 68}, {446, 70}, {449, 45}, {451, 25}, {453, 38}, {457, 96},
        {458, 47}, {459, 65}, {464, 71}, {465, 21}, {468, 30}, {469, 110}, {470, 53}, {471, 23}, {472, 42}, {473, 98},
        {474, 23}, {475, 40}, {477, 71}, {478, 64}, {479, 61}, {481, 16}, {482, 26}, {483, 16}, {484, 22}, {486, 93},
        {487, 59}, {490, 28}, {491, 25}, {492, 27}, {493, 40}, {494, 25}, {495, 32}, {496, 26}, {497, 18}, {498, 50},
        {499, 16}, {500, 24}, {501, 63}, {502, 22}, {503, 16}, {504, 44}, {505, 27}, {506, 30}, {507, 109}, {508, 60},
        {509, 61}, {511, 16}, {513, 16}, {514, 39}, {515, 27}, {517, 23}, {519, 29}, {520, 44}, {523, 70}, {524, 35},
        {525, 41}, {527, 45}, {528, 22}, {529, 35}, {530, 41}, {531, 49}, {532, 63}, {533, 16}, {536, 21}, {539, 20},
        {540, 26},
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

/// Finds a set's cap in a list, as wsmod_kept_road does.
///
/// @param caps    The list.
/// @param count   How many it has.
/// @param set_id  The set's number.
/// @return Its cap, or WSMOD_KEPT_NO_CAP.
static uint32_t find_cap(const DensityCap* caps, const size_t count, const uint32_t set_id) {
    size_t first = 0;
    size_t end = count;
    while (first < end) {
        const size_t middle = first + (end - first) / 2;
        if (caps[middle].id == set_id) {
            return caps[middle].most_sixteenths;
        }
        if (caps[middle].id < set_id) {
            first = middle + 1;
        }
        else {
            end = middle;
        }
    }
    return WSMOD_KEPT_NO_CAP;
}

/// The lower of its caps in both lists.
uint32_t wsmod_kept_set_most(const uint32_t set_id) {
    const uint32_t solid = find_cap(SET_CAPS, sizeof SET_CAPS / sizeof SET_CAPS[0], set_id);
    const uint32_t full = find_cap(FULL_SETS, sizeof FULL_SETS / sizeof FULL_SETS[0], set_id);
    return solid < full ? solid : full;
}
