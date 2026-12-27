// kept_sets.c - the hook on the start of a square's job (see kept_sets.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kept_sets.h"

#include "kept_lists.h"
#include "plant_layout.h"
#include "raised_grass.h"
#include "square_limits.h"
#include "square_log.h"
#include "turned_plants.h"
#include "wall_guard.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static constexpr uint32_t START_SQUARE_RVA = 0x381300;
#define START_SQUARE_START "40 56 57 48 81 EC C8 00 00 00 48 8B 01 48 8B F9 F7 80 E8 00 00 00 00 40 00 00 75 0F"

/// Where a square keeps its ground textures, its plant sets (each texture's four together) and its running job.
static constexpr size_t SQUARE_LAYERS = 0x38;
static constexpr size_t SQUARE_SETS = 0x200;
static constexpr size_t SQUARE_JOB = 0x360;
/// A scene's list of results that no job uses: a few in all, and a square cannot start without one.
static constexpr size_t SCENE_FREE_RESULTS = 0x9f8;
/// Where a ground texture keeps its number in WorldLayer.tbl, and a plant set its number in WorldClutter.tbl
/// and its density.
static constexpr size_t LAYER_ID = 0x0c;
static constexpr size_t SET_ID = 0x18;
static constexpr size_t SET_DENSITY = 0x28;
/// Where a plant set keeps how many plants it has and the pointers to them, and a plant the angles it is turned between
/// (a WSModTurnRange).
static constexpr size_t SET_PLANT_COUNT = 0x2c;
static constexpr size_t SET_PLANTS = 0x30;
static constexpr size_t PLANT_TURN = 0x30;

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
                         LoweredDensity lowered[WSMOD_SQUARE_LAYERS * WSMOD_SETS_PER_LAYER]) {
    uint8_t* const* layers = (uint8_t* const*)(square + SQUARE_LAYERS);
    uint8_t* const* sets = (uint8_t* const*)(square + SQUARE_SETS);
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

/// Changes the angles of one plant: any direction for a listed one, a small turn for one that has a single angle.
///
/// @param set_id  Its set's number in WorldClutter.tbl.
/// @param index   Its place among the set's plants.
/// @param plant   The plant.
/// @param ours    True for our angles, false for the game's.
/// @return True if they changed.
static bool turn_plant(const uint32_t set_id, const size_t index, uint8_t* plant, const bool ours) {
    WSModTurnRange turn;
    memcpy(&turn, plant + PLANT_TURN, sizeof turn);
    WSModTurnRange game;
    const bool changed = wsmod_turned_plant(set_id, index, &game) ? wsmod_turned_range(game, ours, &turn)
                                                                  : wsmod_loosened_range(ours, &turn);
    if (changed) {
        memcpy(plant + PLANT_TURN, &turn, sizeof turn);
    }
    return changed;
}

/// Gives the plants of a square's sets our angles (turned_plants, raised_grass) or the game's. This stays, as the job
/// reads them while it runs, on another thread: every square is started through here, so they are right before any job
/// reads them, and the off switch has every square started again.
///
/// @param square  The square.
/// @param ours    True for our angles, false for the game's.
static void turn_plants(const uint8_t* square, const bool ours) {
    uint8_t* const* sets = (uint8_t* const*)(square + SQUARE_SETS);
    for (size_t slot = 0; slot < WSMOD_SQUARE_LAYERS * WSMOD_SETS_PER_LAYER; slot++) {
        const uint8_t* set = sets[slot];
        if (set == nullptr) {
            continue;
        }
        const uint32_t set_id = *(const uint32_t*)(set + SET_ID);
        const uint32_t count = *(const uint32_t*)(set + SET_PLANT_COUNT);
        uint8_t* const* plants = (uint8_t* const*)(set + SET_PLANTS);
        unsigned changed = 0;
        for (size_t i = 0; i < count && i < WSMOD_PLANTS_PER_SET; i++) {
            if (plants[i] != nullptr) {
                changed += turn_plant(set_id, i, plants[i], ours);
                wsmod_raised_grass_prepare(plants[i], ours);
            }
        }
        if (changed > 0) {
            wsmod_log("foliage: %u of the %u plants of set %u turn %s", changed, count, set_id,
                      ours ? "more freely" : "as in the game");
        }
    }
}

/// Whether a square's job can start now. A square that waits comes by every frame.
///
/// @param square  The square of ground.
/// @return False if it runs already, or all results are in use.
static bool can_start(const uint8_t* square) {
    const uint8_t* scene = *(const uint8_t* const*)square;
    return *(void* const*)(square + SQUARE_JOB) == nullptr &&
        *(void* const*)(scene + SCENE_FREE_RESULTS) != nullptr;
}

/// Replacement for FUN_140381300 (see StartSquare): if it is to start the job, with the plants' angles changed, the
/// solid things around it noted and the kept sets' densities lowered.
///
/// @param square  The square of ground, passed through.
/// @return What the game's returned.
static uint64_t start_square_detour(uint8_t* square) {
    const int64_t since = wsmod_square_log_look();
    if (!can_start(square)) {
        const bool had_job = *(void* const*)(square + SQUARE_JOB) != nullptr;
        const uint64_t looked_after = g_real_start_square(square);
        wsmod_square_log_looked_after(since, false, had_job && (uint32_t)looked_after != 0);
        return looked_after;
    }
    turn_plants(square, wsmod_square_limits_raised());
    wsmod_wall_guard_starting(square);
    LoweredDensity lowered[WSMOD_SQUARE_LAYERS * WSMOD_SETS_PER_LAYER];
    const uint32_t sixteenths = wsmod_square_limits_sixteenths();
    const size_t count = sixteenths != WSMOD_SQUARE_GAME_SIXTEENTHS ? lower_kept(square, sixteenths, lowered) : 0;
    const uint64_t returned = g_real_start_square(square);
    for (size_t i = 0; i < count; i++) {
        *lowered[i].density = lowered[i].was;
    }
    const bool started = *(void* const*)(square + SQUARE_JOB) != nullptr;
    if (!started) {
        wsmod_wall_guard_stopped(square); // it waits
    }
    wsmod_square_log_looked_after(since, started, false);
    return returned;
}

/// Checks the bytes, then hooks it.
bool wsmod_kept_sets_start() {
    if (!wsmod_game_image_matches_pattern(START_SQUARE_RVA, START_SQUARE_START) ||
        !wsmod_hook_install(START_SQUARE_RVA, (void*)start_square_detour, (void**)&g_real_start_square)) {
        wsmod_log("foliage: the start of a square's plants cannot be hooked: the density and the plants' "
                  "directions stay the game's");
        return false;
    }
    return true;
}
