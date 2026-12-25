// fields - reading what the game's objects keep
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FIELDS_H
#define WSMOD_FIELDS_H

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

/// Call to write one.
///
/// @param at       Where it is: the object and its offset in it.
/// @param pointer  The pointer.
static inline void wsmod_set_pointer_at(uint8_t* at, const uint8_t* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

#endif
