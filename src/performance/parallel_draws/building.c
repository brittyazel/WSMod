// building.c - see building.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "building.h"

#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>

/// An item's part of a building (class C_140b62ad0), the part's file, which other buildings of the same kind share, and
/// the file's load: nullptr once it has been finished.
static constexpr size_t ITEM_PART = 0x30;
static constexpr size_t PART_FILE = 0x18;
static constexpr size_t FILE_LOAD = 0x00;

/// Follows the three pointers.
bool wsmod_building_loading(const void* item) {
    const uint8_t* part = item ? wsmod_pointer_at((const uint8_t*)item + ITEM_PART) : nullptr;
    const uint8_t* file = part ? wsmod_pointer_at(part + PART_FILE) : nullptr;
    return !file || wsmod_pointer_at(file + FILE_LOAD) != nullptr;
}
