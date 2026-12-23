// character_list.c - taking characters off a view's list (see character_list.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "character_list.h"

#include "../../utils/body_box.h"

#include <math.h>
#include <string.h>

/// The scene's box of a character: the smallest corner, then (+0x10) the largest.
static constexpr size_t BOX_MIN = 0x100;
static constexpr size_t BOX_MAX = 0x110;
/// Where a model keeps its matrix to the world, and the box round its body in its own space.
static constexpr size_t MODEL_MATRIX = 0x50;
static constexpr size_t MODEL_BODY_MIN = 0x610;
static constexpr size_t MODEL_BODY_MAX = 0x620;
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

/// Reads the scene's box of a character.
///
/// @param character  The character.
/// @param min        Receives its smallest corner.
/// @param max        Receives its largest corner.
/// @return False if it is not a box (empty, or not numbers).
static bool scene_box(const uint8_t* character, float min[3], float max[3]) {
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

/// The body's, cut to the scene's; the scene's if there is none, or nothing is left of it (one of the two is out of
/// date).
bool wsmod_character_box(const uint8_t* character, const float margin_m, float min[3], float max[3]) {
    const uint8_t* model = read_pointer(character + WSMOD_CHARACTER_MODEL);
    if (!model || !scene_box(character, min, max)) {
        return false;
    }
    float matrix[4][4];
    float body_min[3];
    float body_max[3];
    memcpy(matrix, model + MODEL_MATRIX, sizeof matrix);
    memcpy(body_min, model + MODEL_BODY_MIN, sizeof body_min);
    memcpy(body_max, model + MODEL_BODY_MAX, sizeof body_max);
    float world_min[3];
    float world_max[3];
    if (!wsmod_body_box(body_min, body_max, matrix, margin_m, world_min, world_max)) {
        return true;
    }
    for (int axis = 0; axis < 3; axis++) {
        world_min[axis] = fmaxf(world_min[axis], min[axis]);
        world_max[axis] = fminf(world_max[axis], max[axis]);
        if (!(world_min[axis] < world_max[axis])) {
            return true;
        }
    }
    memcpy(min, world_min, sizeof world_min);
    memcpy(max, world_max, sizeof world_max);
    return true;
}

/// Walks the list, the next character read before one is unlinked.
WSModCharactersLeftOut wsmod_character_list_filter(uint8_t* scene, const float margin_m,
                                                   WSModCharacterLeaveOut* leave_out, void* context) {
    WSModCharactersLeftOut result = {};
    uint8_t* character = read_pointer(scene + WSMOD_CHARACTER_LIST);
    while (character) {
        uint8_t* next = read_pointer(character + NEXT);
        result.listed++;
        float min[3];
        float max[3];
        if (wsmod_character_box(character, margin_m, min, max) && leave_out(context, character, min, max)) {
            unlink_character(character);
            result.left_out++;
        }
        character = next;
    }
    return result;
}
