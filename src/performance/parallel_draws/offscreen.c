// offscreen.c - see offscreen.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "offscreen.h"

#include "../../platform/game/render_sort.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static constexpr size_t HANDLER_OWNER = 0x10;
static constexpr size_t OWNER_FLAGS = 0x570;
/// The kind: the item's submesh entry has an index (u16) into the model's entries, whose byte at ENTRY_KIND indexes the
/// helper's table of ints.
static constexpr size_t SUBMESH_INDEX = 0x16;
static constexpr size_t MODEL_ENTRIES = 0x450;
static constexpr size_t ENTRY_SIZE = 0x60;
static constexpr size_t ENTRY_KIND = 0x58;
static constexpr size_t HELPER_KIND_TABLE = 0x450;
static constexpr int32_t OFFSCREEN_KIND = 1;

/// Looks at the owner's bit first, which is seldom set, then follows the item to its kind.
bool wsmod_offscreen_batch(const void* handler, const void* item, const void* helper) {
    const uint8_t* owner = wsmod_pointer_at((const uint8_t*)handler + HANDLER_OWNER);
    if (!owner || (owner[OWNER_FLAGS] & 1) == 0) {
        return false;
    }
    const uint8_t* model = item ? wsmod_pointer_at((const uint8_t*)item + WSMOD_RENDER_ITEM_MODEL) : nullptr;
    const uint8_t* submesh = item ? wsmod_pointer_at((const uint8_t*)item + WSMOD_RENDER_ITEM_SUBMESH) : nullptr;
    const uint8_t* entries = model ? wsmod_pointer_at(model + MODEL_ENTRIES) : nullptr;
    const uint8_t* table = helper ? wsmod_pointer_at((const uint8_t*)helper + HELPER_KIND_TABLE) : nullptr;
    if (!submesh || !entries || !table) {
        return true; // the game draws it, as it would have
    }
    uint16_t index;
    memcpy(&index, submesh + SUBMESH_INDEX, sizeof index);
    const uint8_t kind = entries[(size_t)index * ENTRY_SIZE + ENTRY_KIND];
    int32_t value;
    memcpy(&value, table + (size_t)kind * sizeof value, sizeof value);
    return value == OFFSCREEN_KIND;
}
