// ground_squares.c - see ground_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_squares.h"

#include "../../utils/fields.h"

#include <string.h>

/// Where a scene has how many columns and rows there is room for (two int32_t), and the table: a pointer for each
/// square, row by row, that of a column and row at their remainders.
static constexpr size_t SCENE_ROOM = 0x89c;
static constexpr size_t SCENE_TABLE = 0x8e0;

/// By the remainders, once it is within what is loaded.
const uint8_t* wsmod_ground_square(const uint8_t* scene, const int32_t column, const int32_t row) {
    int32_t loaded[4];
    int32_t room[2];
    memcpy(loaded, scene + WSMOD_SCENE_LOADED, sizeof loaded);
    memcpy(room, scene + SCENE_ROOM, sizeof room);
    const uint8_t* table = wsmod_pointer_at(scene + SCENE_TABLE);
    const bool has_room = table && room[0] > 0 && room[1] > 0;
    const bool on_map = column >= 0 && row >= 0;
    const bool is_loaded = column >= loaded[0] && row >= loaded[1] && column < loaded[2] && row < loaded[3];
    if (!has_room || !on_map || !is_loaded) {
        return nullptr;
    }
    const size_t place = (size_t)(row % room[1]) * (size_t)room[0] + (size_t)(column % room[0]);
    return wsmod_pointer_at(table + place * sizeof(void*));
}
