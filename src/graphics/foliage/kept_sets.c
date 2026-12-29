// kept_sets.c - the densities of what does not get all of a raised one (see kept_sets.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_sets.h"

#include "kept_lists.h"
#include "square_limits.h"

/// Where a square keeps its ground textures.
static constexpr size_t SQUARE_LAYERS = 0x38;
/// Where a ground texture keeps its number in WorldLayer.tbl, and a plant set its number in WorldClutter.tbl
/// and its density.
static constexpr size_t LAYER_ID = 0x0c;
static constexpr size_t SET_ID = 0x18;
static constexpr size_t SET_DENSITY = 0x28;

/// Squares share their sets, and two textures of one square may have the same: it then gets the lower of the two.
size_t wsmod_kept_sets_lower(const uint8_t* square, const uint32_t sixteenths,
                             WSModLoweredDensity lowered[WSMOD_SQUARE_SETS]) {
    uint8_t* const* layers = (uint8_t* const*)(square + SQUARE_LAYERS);
    uint8_t* const* sets = (uint8_t* const*)(square + WSMOD_SQUARE_SET_LIST);
    size_t count = 0;
    for (size_t layer = 0; layer < WSMOD_SQUARE_LAYERS; layer++) {
        if (layers[layer] == nullptr) {
            continue;
        }
        const bool road = wsmod_kept_road(*(const uint32_t*)(layers[layer] + LAYER_ID));
        for (size_t slot = 0; slot < WSMOD_SETS_PER_LAYER; slot++) {
            uint8_t* set = sets[layer * WSMOD_SETS_PER_LAYER + slot];
            if (set == nullptr) {
                continue;
            }
            const uint32_t most = road
                                      ? WSMOD_SQUARE_GAME_SIXTEENTHS
                                      : wsmod_kept_set_most(*(const uint32_t*)(set + SET_ID));
            if (most >= sixteenths) {
                continue;
            }
            float* density = (float*)(set + SET_DENSITY);
            size_t known = 0;
            while (known < count && lowered[known].density != density) {
                known++;
            }
            if (known == count) {
                const WSModLoweredDensity one = {.density = density, .was = *density};
                lowered[count] = one;
                count++;
            }
            const float kept = lowered[known].was * (float)most / (float)sixteenths;
            if (kept < *density) {
                *density = kept;
            }
        }
    }
    return count;
}

/// Each set is in the list once.
void wsmod_kept_sets_put_back(const WSModLoweredDensity* lowered, const size_t count) {
    for (size_t i = 0; i < count; i++) {
        *lowered[i].density = lowered[i].was;
    }
}
