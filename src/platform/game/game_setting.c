// game_setting.c - see game_setting.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_setting.h"

#include "image.h"

#include "../memory.h"

#include <stddef.h>
#include <string.h>

/// As many levels as a setting has values for.
#define LEVELS 4
/// Which level is set, for all settings: a pointer to it. Below 0: not yet.
static constexpr uint32_t LEVEL_POINTER_RVA = 0xc63750;
/// No setting's name is longer.
#define MOST_LETTERS 64

/// The object, as far as it is known.
struct WSModGameSetting {
    const void* table;
    const uint16_t* name;
    int32_t highest; ///< The highest level that has a value of its own.
    int32_t unknown[3];
    float values[LEVELS]; ///< For each level.
};

static_assert(offsetof(WSModGameSetting, name) == 0x08 && offsetof(WSModGameSetting, highest) == 0x10 &&
    offsetof(WSModGameSetting, values) == 0x20);

/// By its name, which says that this is the setting.
const WSModGameSetting* wsmod_game_setting(const uint32_t rva, const uint16_t* name) {
    const WSModGameSetting* setting = wsmod_game_image_rva_to_ptr(rva, sizeof *setting);
    if (!setting) {
        return nullptr;
    }
    size_t letters = 0;
    while (letters < MOST_LETTERS && name[letters] != 0) {
        letters++;
    }
    uint16_t found[MOST_LETTERS + 1] = {};
    const size_t size = (letters + 1) * sizeof *name;
    const bool same = wsmod_memory_read((uintptr_t)setting->name, found, size) && memcmp(found, name, size) == 0;
    return same ? setting : nullptr;
}

/// A level above its highest has that one's value.
float wsmod_game_setting_number(const WSModGameSetting* setting) {
    const int32_t* const* level_pointer = wsmod_game_image_rva_to_ptr(LEVEL_POINTER_RVA, sizeof *level_pointer);
    if (!setting || !level_pointer || !*level_pointer) {
        return 0.0f;
    }
    const int32_t set = **level_pointer;
    const int32_t level = set < setting->highest ? set : setting->highest;
    return level >= 0 && level < LEVELS ? setting->values[level] : 0.0f;
}
