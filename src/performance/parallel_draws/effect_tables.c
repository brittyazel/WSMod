// effect_tables.c - see effect_tables.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "effect_tables.h"

#include "../../platform/game/image.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>

/// Makes a particle emitter's table, unless it has one.
typedef void __attribute__((ms_abi)) TableMake(void* emitter);

static constexpr uint32_t TABLE_MAKE_RVA = 0x3135b0;
static constexpr uint8_t TABLE_MAKE_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x48, 0x83, 0xb9, 0x80, 0x04, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xd9, 0x0f,
    };
static constexpr size_t EMITTER_TABLE = 0x480;

static TableMake* g_make;

/// Checks the function's bytes and keeps where it is.
bool wsmod_effect_tables_known() {
    if (!wsmod_game_image_matches(TABLE_MAKE_RVA, TABLE_MAKE_BYTES, sizeof TABLE_MAKE_BYTES)) {
        return false;
    }
    g_make = wsmod_game_image_rva_to_ptr(TABLE_MAKE_RVA, sizeof TABLE_MAKE_BYTES);
    return g_make != nullptr;
}

/// With the game's function.
void wsmod_effect_tables_make(void* emitter) {
    if (!wsmod_pointer_at((const uint8_t*)emitter + EMITTER_TABLE)) {
        g_make(emitter);
    }
}
