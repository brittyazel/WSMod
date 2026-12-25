// layer_table - the game's table of what ground can be made of
//
// DB\WorldLayer.tbl: the textures the map files give numbers of, how much ground one covers, and its average colour.
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAYER_TABLE_H
#define WSMOD_DISTANCE_RENDER_LAYER_TABLE_H

#include <stddef.h>
#include <stdint.h>

/// The longest name of a texture's file, with its end.
#define WSMOD_LAYER_NAME_MAX 260

/// A texture of the ground.
typedef struct {
    uint16_t file[WSMOD_LAYER_NAME_MAX]; ///< Its file; empty: it has none.
    float metres; ///< How much ground it covers in each direction.
    uint8_t average[3]; ///< Its average colour: red, green, blue.
} WSModLayer;

/// Call to find a texture by its number.
///
/// @param table   The table's file.
/// @param size    Its size in bytes.
/// @param number  The number.
/// @param out     Receives it.
/// @return False if it is not in the table, or the table is not one of the build this knows.
[[nodiscard]] bool wsmod_layer_find(const void* table, size_t size, uint32_t number, WSModLayer* out);

#endif
