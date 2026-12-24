// raised_grass.c - the hook between placing a square's plants and writing them (see raised_grass.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "raised_grass.h"

#include "grass_lean.h"
#include "wall_guard.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static constexpr uint32_t RESIZE_POINTS_RVA = 0x389e30;
#define RESIZE_POINTS_START \
        "48 89 5C 24 10 57 48 83 EC 20 48 8B FA 48 8B D9 48 39 51 08 0F 87 F5 00 00 00 48 8B 09 41 B8 38 00 00 00"

/// Where the job's result keeps its list of points, its list of placed plants (each a pointer and a count) and, for
/// each of the square's plant sets, the pointers to the set's plants.
static constexpr size_t RESULT_POINTS = 0x10;
static constexpr size_t RESULT_PLACED = 0x68;
static constexpr size_t RESULT_PLACED_COUNT = 0x70;
static constexpr size_t RESULT_SET_PLANTS = 0x120;
static constexpr size_t RESULT_SET_SIZE = 0x40;
static constexpr size_t SETS = 16;
static constexpr size_t PLANTS_PER_SET = 6;
/// What a placed plant has where: its position, the direction of its up, its scale, its turn, and its plant.
static constexpr size_t PLACED_SIZE = 0x80;
static constexpr size_t PLACED_POSITION = 0x10;
static constexpr size_t PLACED_UP = 0x20;
static constexpr size_t PLACED_SCALE = 0x64;
static constexpr size_t PLACED_TURN = 0x68;
static constexpr size_t PLACED_PLANT = 0x70;
/// Where a plant keeps its flags, and the pointer to its model's path.
static constexpr size_t PLANT_FLAGS = 0x24;
static constexpr size_t PLANT_PATH = 0x40;
/// The flag of a plant that stands square to the ground: the job uses the up of its record.
static constexpr uint32_t FLAG_FOLLOWS_GROUND = 2;

/// FUN_140389e30: makes a list of points longer or shorter (a worker thread; the job calls it as it starts, with 0, and
/// when it has placed its plants).
///
/// @param list   The list, in the job's result.
/// @param count  How many points it is to have.
typedef void ResizePoints(uint8_t* list, uint64_t count);

/// A plant of the square that is a listed grass.
typedef struct {
    const uint8_t* plant;
    const WSModGrassLean* lean;
} SquareGrass;

static ResizePoints resize_points_detour;
static ResizePoints* g_real_resize_points;

static atomic_bool g_on; ///< Written by the main thread, read by the workers.
static atomic_uint g_raised; ///< Tufts tipped up.
static bool g_logged; ///< Main thread.

/// Looks up how a plant's model lies.
///
/// @param plant  The plant, or nullptr.
/// @return It, or nullptr if the plant is not a listed grass.
static const WSModGrassLean* lean_of_plant(const uint8_t* plant) {
    const uint16_t* path = plant != nullptr ? *(const uint16_t* const*)(plant + PLANT_PATH) : nullptr;
    return path != nullptr ? wsmod_grass_lean_of(path) : nullptr;
}

/// Finds the listed grasses among a square's plants.
///
/// @param result  The job's result.
/// @param found   Receives them.
/// @return How many.
static size_t find_grass(const uint8_t* result, SquareGrass found[SETS * PLANTS_PER_SET]) {
    size_t count = 0;
    for (size_t set = 0; set < SETS; set++) {
        const uint8_t* const* plants = (const uint8_t* const*)(result + RESULT_SET_PLANTS + set * RESULT_SET_SIZE);
        for (size_t i = 0; i < PLANTS_PER_SET; i++) {
            const WSModGrassLean* lean = lean_of_plant(plants[i]);
            if (lean != nullptr) {
                const SquareGrass one = {.plant = plants[i], .lean = lean};
                found[count++] = one;
            }
        }
    }
    return count;
}

/// Tips up one placed tuft: from the ground's normal, or from upright if the game stands it so.
///
/// @param placed  The game's record of it.
/// @param lean    How its model lies.
static void raise_placed(uint8_t* placed, const WSModGrassLean* lean) {
    WSModPlacedPlant tuft;
    memcpy(tuft.position, placed + PLACED_POSITION, sizeof tuft.position);
    memcpy(tuft.up, placed + PLACED_UP, sizeof tuft.up);
    if (!lean->follows_ground) {
        static const float UPRIGHT[3] = {0.0f, 1.0f, 0.0f};
        memcpy(tuft.up, UPRIGHT, sizeof tuft.up);
    }
    memcpy(&tuft.scale, placed + PLACED_SCALE, sizeof tuft.scale);
    memcpy(&tuft.turn, placed + PLACED_TURN, sizeof tuft.turn);
    wsmod_grass_lean_raise(lean, &tuft);
    memcpy(placed + PLACED_POSITION, tuft.position, sizeof tuft.position);
    memcpy(placed + PLACED_UP, tuft.up, sizeof tuft.up);
}

/// Tips up the listed grass among the plants a job has placed.
///
/// @param result  The job's result.
static void raise_grass(uint8_t* result) {
    SquareGrass grass[SETS * PLANTS_PER_SET];
    const size_t kinds = find_grass(result, grass);
    if (kinds == 0) {
        return;
    }
    uint8_t* placed = *(uint8_t* const*)(result + RESULT_PLACED);
    const uint64_t count = *(const uint64_t*)(result + RESULT_PLACED_COUNT);
    unsigned raised = 0;
    for (uint64_t i = 0; i < count; i++, placed += PLACED_SIZE) {
        const uint8_t* plant = *(const uint8_t* const*)(placed + PLACED_PLANT);
        for (size_t kind = 0; kind < kinds; kind++) {
            if (grass[kind].plant == plant) {
                raise_placed(placed, grass[kind].lean);
                raised++;
                break;
            }
        }
    }
    atomic_fetch_add(&g_raised, raised);
}

/// Replacement for FUN_140389e30 (see ResizePoints): when the plants are placed, the grass is tipped up first and those
/// that come out of a wall are left out.
///
/// @param list   The list, passed through.
/// @param count  Its new length, passed through.
static void resize_points_detour(uint8_t* list, const uint64_t count) {
    if (count > 0 && atomic_load(&g_on)) {
        raise_grass(list - RESULT_POINTS);
    }
    if (count > 0) {
        wsmod_wall_guard_placed(list - RESULT_POINTS);
    }
    g_real_resize_points(list, count);
}

/// Checks the bytes, then hooks it.
void wsmod_raised_grass_start() {
    if (!wsmod_game_image_matches_pattern(RESIZE_POINTS_RVA, RESIZE_POINTS_START) ||
        !wsmod_hook_install(RESIZE_POINTS_RVA, (void*)resize_points_detour, (void**)&g_real_resize_points)) {
        wsmod_log("foliage: the job that writes the plants cannot be hooked: grass lies as in the game");
    }
}

/// Without the hook the flag stays the game's.
void wsmod_raised_grass_prepare(uint8_t* plant, const bool on) {
    const WSModGrassLean* lean = g_real_resize_points != nullptr ? lean_of_plant(plant) : nullptr;
    if (lean == nullptr || lean->follows_ground) {
        return;
    }
    uint32_t* flags = (uint32_t*)(plant + PLANT_FLAGS);
    const uint32_t wanted = on ? *flags | FLAG_FOLLOWS_GROUND : *flags & ~FLAG_FOLLOWS_GROUND;
    if (*flags != wanted) {
        *flags = wanted;
    }
}

/// Logs the first tufts here, as the workers should not wait for the log.
void wsmod_raised_grass_frame(const bool on) {
    atomic_store(&g_on, on);
    const unsigned raised = g_logged ? 0 : atomic_load(&g_raised);
    if (raised > 0) {
        g_logged = true;
        wsmod_log("foliage: grass that lies flat is tipped up to 45 degrees, give or take 5 (%u tufts so far)", raised);
    }
}
