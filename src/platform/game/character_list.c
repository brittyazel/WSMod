// character_list.c - taking characters off a view's list (see character_list.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "character_list.h"

#include <math.h>
#include <string.h>

/// A character's world box: the smallest corner, then (+0x10) the largest.
static constexpr size_t BOX_MIN = 0x100;
static constexpr size_t BOX_MAX = 0x110;
static constexpr size_t LINK = 0x440;
static constexpr size_t NEXT = 0x448;

/// Reads a pointer field.
///
/// @param at  Where it is.
/// @return The pointer.
static uint8_t* read_pointer(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Writes a pointer field.
///
/// @param at       Where it is.
/// @param pointer  The pointer.
static void write_pointer(uint8_t* at, const uint8_t* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Unlinks a character: the pointer to it now points at the next, which knows it, and its own links are cleared.
///
/// @param character  The character.
static void unlink_character(uint8_t* character) {
    uint8_t* link = read_pointer(character + LINK);
    uint8_t* next = read_pointer(character + NEXT);
    if (link) {
        write_pointer(link, next);
    }
    if (next) {
        write_pointer(next + LINK, link);
    }
    write_pointer(character + LINK, nullptr);
    write_pointer(character + NEXT, nullptr);
}

/// Reads a character's box.
///
/// @param character  The character.
/// @param min        Receives the smallest corner.
/// @param max        Receives the largest.
/// @return False if it is not a box.
static bool read_box(const uint8_t* character, float min[3], float max[3]) {
    memcpy(min, character + BOX_MIN, 3 * sizeof(float));
    memcpy(max, character + BOX_MAX, 3 * sizeof(float));
    for (int axis = 0; axis < 3; axis++) {
        const bool is_box = isfinite(min[axis]) && isfinite(max[axis]) && min[axis] < max[axis];
        if (!is_box) {
            return false;
        }
    }
    return true;
}

/// Walks the list, the next character read before one is unlinked.
WSModCharactersLeftOut wsmod_character_list_filter(uint8_t* scene, WSModCharacterLeaveOut* leave_out, void* context) {
    WSModCharactersLeftOut result = {};
    uint8_t* character = read_pointer(scene + WSMOD_CHARACTER_LIST);
    while (character) {
        uint8_t* next = read_pointer(character + NEXT);
        result.listed++;
        float min[3];
        float max[3];
        if (read_pointer(character + WSMOD_CHARACTER_MODEL) && read_box(character, min, max) &&
            leave_out(context, character, min, max)) {
            unlink_character(character);
            result.left_out++;
        }
        character = next;
    }
    return result;
}
