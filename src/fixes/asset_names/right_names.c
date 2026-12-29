// right_names.c - looking a name up (see right_names.h; the list is in names.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "right_names.h"

/// A character as names are compared: a small letter, and a backslash for a slash.
///
/// @param letter  The character.
/// @return It.
static uint32_t folded(const uint32_t letter) {
    if (letter >= 'A' && letter <= 'Z') {
        return letter - 'A' + 'a';
    }
    return letter == '/' ? '\\' : letter;
}

/// Compares a name with one of the list's.
///
/// @param name   The name.
/// @param known  The list's.
/// @return Below 0 if the name comes first, 0 if they are the same, above 0 if it comes after.
static int compare(const uint16_t* name, const char* known) {
    size_t i = 0;
    while (name[i] != 0 && folded(name[i]) == folded((unsigned char)known[i])) {
        i++;
    }
    const uint32_t asked = folded(name[i]);
    const uint32_t listed = folded((unsigned char)known[i]);
    return asked < listed ? -1 : asked > listed;
}

/// Halves the list until the name is found.
int wsmod_asset_names_find(const uint16_t* name) {
    if (!name) {
        return -1;
    }
    size_t first = 0;
    size_t end = WSMOD_ASSET_NAME_COUNT;
    while (first < end) {
        const size_t middle = first + (end - first) / 2;
        const int order = compare(name, WSMOD_ASSET_NAMES[middle].wrong);
        if (order == 0) {
            return (int)middle;
        }
        if (order < 0) {
            end = middle;
        }
        else {
            first = middle + 1;
        }
    }
    return -1;
}
