// placed_plants.c - changing the job's records of its plants (see placed_plants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "placed_plants.h"

#include "grass_lean.h"
#include "place_number.h"
#include "plant_layout.h"
#include "turned_plants.h"

#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

/// Where a plant set keeps how many plants it has and the pointers to them.
static constexpr size_t SET_PLANT_COUNT = 0x2c;
static constexpr size_t SET_PLANTS = 0x30;
/// Where a plant keeps the two angles it is turned between, and the pointer to its model's path.
static constexpr size_t PLANT_TURN_FROM = 0x30;
static constexpr size_t PLANT_TURN_TO = 0x34;
static constexpr size_t PLANT_PATH = 0x40;

/// A plant of the square that does not stay as the game places it.
typedef struct {
    const uint8_t* plant;
    const WSModGrassLean* lean; ///< How its model lies, or nullptr if it is not tipped up.
    float most_turn; ///< How far it is turned on, to either side.
} ChangedPlant;

static atomic_uint g_turned; ///< Plants turned on.
static atomic_uint g_raised; ///< Tufts tipped up.
static bool g_logged; ///< Main thread.

/// Reads a number out of a plant or a record.
///
/// @param object  It.
/// @param offset  Where.
/// @return The number.
static float float_at(const uint8_t* object, const size_t offset) {
    float number;
    memcpy(&number, object + offset, sizeof number);
    return number;
}

/// Gets the path of a plant's model.
///
/// @param plant  The plant, or nullptr.
/// @return It, or nullptr.
static const uint16_t* path_of(const uint8_t* plant) {
    return plant != nullptr ? (const uint16_t*)wsmod_pointer_at(plant + PLANT_PATH) : nullptr;
}

/// Finds those among a square's plants that are to be changed.
///
/// @param result  The job's result.
/// @param found   Receives them.
/// @return How many.
static size_t find_changed(const uint8_t* result, ChangedPlant found[WSMOD_SQUARE_PLANTS]) {
    size_t count = 0;
    for (size_t set = 0; set < WSMOD_SQUARE_SETS; set++) {
        const uint8_t* plants = result + WSMOD_RESULT_SET_PLANTS + set * WSMOD_RESULT_SET_SIZE;
        for (size_t i = 0; i < WSMOD_PLANTS_PER_SET; i++) {
            const uint8_t* plant = wsmod_pointer_at(plants + i * sizeof plant);
            const uint16_t* path = path_of(plant);
            if (path == nullptr) {
                continue;
            }
            const float from = float_at(plant, PLANT_TURN_FROM);
            const float to = float_at(plant, PLANT_TURN_TO);
            const ChangedPlant one = {
                    .plant = plant,
                    .lean = wsmod_grass_lean_of(path),
                    .most_turn = wsmod_turned_plants_most(path, from, to),
                };
            if (one.lean != nullptr || one.most_turn > 0.0f) {
                found[count] = one;
                count++;
            }
        }
    }
    return count;
}

/// Turns one placed plant on, as far as its place says.
///
/// @param placed  The game's record of it.
/// @param most    The most to either side.
static void turn_placed(uint8_t* placed, const float most) {
    float position[3];
    memcpy(position, placed + WSMOD_PLACED_POSITION, sizeof position);
    const float turn = float_at(placed, WSMOD_PLACED_TURN) +
        most * wsmod_place_number(position, WSMOD_PLACE_NUMBER_TURN);
    memcpy(placed + WSMOD_PLACED_TURN, &turn, sizeof turn);
}

/// Tips up one placed tuft: from the ground's normal, or from upright if the game stands it so.
///
/// @param placed  The game's record of it, already turned.
/// @param lean    How its model lies.
static void raise_placed(uint8_t* placed, const WSModGrassLean* lean) {
    WSModPlacedPlant tuft;
    memcpy(tuft.position, placed + WSMOD_PLACED_POSITION, sizeof tuft.position);
    memcpy(tuft.up, placed + WSMOD_PLACED_UP, sizeof tuft.up);
    if (!lean->follows_ground) {
        static const float UPRIGHT[3] = {0.0f, 1.0f, 0.0f};
        memcpy(tuft.up, UPRIGHT, sizeof tuft.up);
    }
    memcpy(&tuft.scale, placed + WSMOD_PLACED_SCALE, sizeof tuft.scale);
    memcpy(&tuft.turn, placed + WSMOD_PLACED_TURN, sizeof tuft.turn);
    wsmod_grass_lean_raise(lean, &tuft);
    memcpy(placed + WSMOD_PLACED_POSITION, tuft.position, sizeof tuft.position);
    memcpy(placed + WSMOD_PLACED_UP, tuft.up, sizeof tuft.up);
}

/// Goes through the records once. A tuft is turned first, as the way it leans turns with it.
void wsmod_placed_plants_change(uint8_t* result) {
    ChangedPlant changed[WSMOD_SQUARE_PLANTS];
    const size_t kinds = find_changed(result, changed);
    uint8_t* records = wsmod_pointer_at(result + WSMOD_RESULT_PLACED);
    const uint64_t count = *(const uint64_t*)(result + WSMOD_RESULT_PLACED_COUNT);
    unsigned turned = 0;
    unsigned raised = 0;
    for (uint64_t i = 0; i < count; i++) {
        uint8_t* placed = records + i * WSMOD_PLACED_SIZE;
        const uint8_t* plant = wsmod_pointer_at(placed + WSMOD_PLACED_PLANT);
        size_t kind = 0;
        while (kind < kinds && changed[kind].plant != plant) {
            kind++;
        }
        if (kind == kinds) {
            continue;
        }
        if (changed[kind].most_turn > 0.0f) {
            turn_placed(placed, changed[kind].most_turn);
            turned++;
        }
        if (changed[kind].lean != nullptr) {
            raise_placed(placed, changed[kind].lean);
            raised++;
        }
    }
    atomic_fetch_add(&g_turned, turned);
    atomic_fetch_add(&g_raised, raised);
}

/// Sets or clears the flag of one plant, if it is a grass the game stands upright.
///
/// @param plant  The plant, or nullptr.
/// @param ours   True to set it, false for the game's.
static void set_flag(uint8_t* plant, const bool ours) {
    const uint16_t* path = path_of(plant);
    const WSModGrassLean* lean = path != nullptr ? wsmod_grass_lean_of(path) : nullptr;
    if (lean == nullptr || lean->follows_ground) {
        return;
    }
    uint32_t* flags = (uint32_t*)(plant + WSMOD_PLANT_FLAGS);
    const uint32_t wanted = ours ? *flags | WSMOD_PLANT_FOLLOWS_GROUND : *flags & ~WSMOD_PLANT_FOLLOWS_GROUND;
    if (*flags != wanted) {
        *flags = wanted;
    }
}

/// The flags stay, as the job reads them while it runs, on another thread: every square is started through here, so
/// they are right before any job reads them, and the off switch has every square started again.
void wsmod_placed_plants_starting(const uint8_t* square, const bool ours) {
    for (size_t slot = 0; slot < WSMOD_SQUARE_SETS; slot++) {
        const uint8_t* set = wsmod_pointer_at(square + WSMOD_SQUARE_SET_LIST + slot * sizeof set);
        const uint32_t count = set != nullptr ? wsmod_number_at(set, SET_PLANT_COUNT) : 0;
        for (size_t i = 0; i < count && i < WSMOD_PLANTS_PER_SET; i++) {
            set_flag(wsmod_pointer_at(set + SET_PLANTS + i * sizeof set), ours);
        }
    }
}

/// Logs the first plants here, as the workers should not wait for the log.
void wsmod_placed_plants_frame() {
    if (g_logged) {
        return;
    }
    const unsigned turned = atomic_load(&g_turned);
    const unsigned raised = atomic_load(&g_raised);
    if (turned > 0 || raised > 0) {
        g_logged = true;
        wsmod_log("foliage: plants that all face one way are turned (%u so far), and grass that lies flat is tipped "
                  "up to 45 degrees, give or take 5 (%u tufts so far)", turned, raised);
    }
}
