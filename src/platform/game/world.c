// world.c - see world.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "world.h"

#include "character_list.h"
#include "image.h"
#include "model_layout.h"
#include "../../utils/fields.h"

#include <string.h>

/// The world object (a pointer to it), and where it keeps its scene and the player's unit, and a unit its character.
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t WORLD_SCENE = 0x7248;
static constexpr size_t WORLD_PLAYER = 0x78;
static constexpr size_t UNIT_CHARACTER = 0x16f0;

/// Reads the global.
uint8_t* wsmod_world() {
    const uint8_t* global = wsmod_game_image_rva_to_ptr(WORLD_RVA, sizeof(void*));
    return global ? wsmod_pointer_at(global) : nullptr;
}

/// By the world's pointer to it.
const uint8_t* wsmod_world_scene() {
    const uint8_t* world = wsmod_world();
    return world ? wsmod_pointer_at(world + WORLD_SCENE) : nullptr;
}

/// The world's pointer to the player's unit, then that one's to its character.
const uint8_t* wsmod_world_player() {
    const uint8_t* world = wsmod_world();
    const uint8_t* unit = world ? wsmod_pointer_at(world + WORLD_PLAYER) : nullptr;
    return unit ? wsmod_pointer_at(unit + UNIT_CHARACTER) : nullptr;
}

/// Its model's, or its mount's.
bool wsmod_world_player_place(float at[3]) {
    const uint8_t* player = wsmod_world_player();
    const uint8_t* model = player ? wsmod_pointer_at(player + WSMOD_CHARACTER_MODEL) : nullptr;
    if (!model) {
        return false;
    }
    memcpy(at, wsmod_model_body(model) + WSMOD_MODEL_PLACE, 3 * sizeof at[0]);
    return true;
}
