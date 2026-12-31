// icon_name.c - see icon_name.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "icon_name.h"

#include <stddef.h>

/// Tries each place in the name.
bool wsmod_icon_name_has(const char16_t* name, const char16_t* piece) {
    for (size_t start = 0; name[start] != 0; start++) {
        size_t length = 0;
        while (piece[length] != 0 && name[start + length] == piece[length]) {
            length++;
        }
        if (piece[length] == 0) {
            return true;
        }
    }
    return false;
}
