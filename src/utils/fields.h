// fields - reading what the game's objects keep
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FIELDS_H
#define WSMOD_FIELDS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Call to read a pointer that an object keeps. The object must be there: nothing is checked.
///
/// @param at  Where the pointer is: the object and its offset in it.
/// @return The pointer.
[[nodiscard]] static inline uint8_t* wsmod_pointer_at(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Call to read a 32-bit number that an object keeps. The object must be there: nothing is checked.
///
/// @param object  The object.
/// @param offset  Where in it.
/// @return The number.
[[nodiscard]] static inline uint32_t wsmod_number_at(const uint8_t* object, const size_t offset) {
    uint32_t number;
    memcpy(&number, object + offset, sizeof number);
    return number;
}

/// Call to read a 32-bit float that an object keeps. The object must be there: nothing is checked.
///
/// @param object  The object.
/// @param offset  Where in it.
/// @return The number.
[[nodiscard]] static inline float wsmod_float_at(const uint8_t* object, const size_t offset) {
    float number;
    memcpy(&number, object + offset, sizeof number);
    return number;
}

/// Call to write a pointer.
///
/// @param at       Where it is: the object and its offset in it.
/// @param pointer  The pointer.
static inline void wsmod_set_pointer_at(uint8_t* at, const uint8_t* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

#endif
