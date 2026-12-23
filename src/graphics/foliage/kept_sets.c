// kept_sets.c - the hook on the start of a square's job (see kept_sets.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_sets.h"

#include "kept_lists.h"
#include "square_limits.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>

static constexpr uint32_t START_SQUARE_RVA = 0x381300;
#define START_SQUARE_START "40 56 57 48 81 EC C8 00 00 00 48 8B 01 48 8B F9 F7 80 E8 00 00 00 00 40 00 00 75 0F"

static constexpr size_t LAYERS = 4; ///< Ground textures a square has.
static constexpr size_t SETS_PER_LAYER = 4; ///< Plant sets each of them has.
/// Where a square keeps its ground textures, its plant sets (each texture's four together) and its running job.
static constexpr size_t SQUARE_LAYERS = 0x38;
static constexpr size_t SQUARE_SETS = 0x200;
static constexpr size_t SQUARE_JOB = 0x360;
/// Where a ground texture keeps its number in WorldLayer.tbl, and a plant set its number in WorldClutter.tbl
/// and its density.
static constexpr size_t LAYER_ID = 0x0c;
static constexpr size_t SET_ID = 0x18;
static constexpr size_t SET_DENSITY = 0x28;

/// FUN_140381300: starts the job that grows a square's plants, or, when it runs already, looks whether it is done and
/// makes the buffers (main thread, each frame until it is).
///
/// @param square  The square of ground.
/// @return 1 when the square is done, 0 when not yet.
typedef uint64_t StartSquare(uint8_t* square);

/// A plant set's density, to be put back.
typedef struct {
    float* density;
    float was;
} LoweredDensity;

static StartSquare start_square_detour;
static StartSquare* g_real_start_square;

/// Lowers the density of the plant sets of a square's roads to the game's, and of its other sets to their caps. Squares
/// share their sets, and two textures of one square may have the same: it then gets the lower of the two.
///
/// @param square      The square.
/// @param sixteenths  The density everything else gets, in sixteenths of the game's.
/// @param lowered     Receives what was lowered.
/// @return How many.
static size_t lower_kept(const uint8_t* square, const uint32_t sixteenths,
                         LoweredDensity lowered[LAYERS * SETS_PER_LAYER]) {
    uint8_t* const* layers = (uint8_t* const*)(square + SQUARE_LAYERS);
    uint8_t* const* sets = (uint8_t* const*)(square + SQUARE_SETS);
    size_t count = 0;
    for (size_t layer = 0; layer < LAYERS; layer++) {
        if (layers[layer] == nullptr) {
            continue;
        }
        const bool road = wsmod_kept_road(*(const uint32_t*)(layers[layer] + LAYER_ID));
        for (size_t slot = 0; slot < SETS_PER_LAYER; slot++) {
            uint8_t* set = sets[layer * SETS_PER_LAYER + slot];
            if (set == nullptr) {
                continue;
            }
            const uint32_t most = road ? WSMOD_SQUARE_GAME_SIXTEENTHS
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
                const LoweredDensity one = {.density = density, .was = *density};
                lowered[count++] = one;
            }
            const float kept = lowered[known].was * (float)most / (float)sixteenths;
            if (kept < *density) {
                *density = kept;
            }
        }
    }
    return count;
}

/// Replacement for FUN_140381300 (see StartSquare): with the kept sets' densities lowered if it is to start the job.
///
/// @param square  The square of ground, passed through.
/// @return What the game's returned.
static uint64_t start_square_detour(uint8_t* square) {
    const uint32_t sixteenths = wsmod_square_limits_sixteenths();
    const bool runs = *(void* const*)(square + SQUARE_JOB) != nullptr;
    if (runs || sixteenths == WSMOD_SQUARE_GAME_SIXTEENTHS) {
        return g_real_start_square(square);
    }
    LoweredDensity lowered[LAYERS * SETS_PER_LAYER];
    const size_t count = lower_kept(square, sixteenths, lowered);
    const uint64_t returned = g_real_start_square(square);
    for (size_t i = 0; i < count; i++) {
        *lowered[i].density = lowered[i].was;
    }
    return returned;
}

/// Checks the bytes, then hooks it.
bool wsmod_kept_sets_start() {
    if (!wsmod_game_image_matches_pattern(START_SQUARE_RVA, START_SQUARE_START) ||
        !wsmod_hook_install(START_SQUARE_RVA, (void*)start_square_detour, (void**)&g_real_start_square)) {
        wsmod_log("foliage: the start of a square's plants cannot be hooked: the density stays the game's");
        return false;
    }
    return true;
}
