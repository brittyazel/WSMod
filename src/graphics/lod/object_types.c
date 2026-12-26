// object_types.c - see object_types.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_types.h"

#include <stddef.h>

/// What the name of every model that can be read has in it.
static constexpr uint16_t MODEL[] = u".m3";

/// The types; the first that takes a model has it. The folders are the game's own.
static const WSModObjectType TYPES[] = {
        // trees. Pieces of them lie about or are put together to something else, and roots lie flat: they would look
        // wrong standing up
        {.folder = u"\\natural\\tree\\", .not_with = u"parts", .most_times_wider = 2.0f, .faces_up = 0.4f},
        // what is lower than trees and seen through as they are
        {.folder = u"\\natural\\plant\\", .most_times_wider = 2.0f, .faces_up = 0.4f},
        {.folder = u"\\natural\\bush\\", .most_times_wider = 2.0f, .faces_up = 0.4f},
        {.folder = u"\\natural\\overgrowth\\", .most_times_wider = 2.0f, .faces_up = 0.4f},
        // rocks, and what is left of felled trees: solid, wide and low, and seen from above as often as not
        {.folder = u"\\natural\\rock\\", .solid = true, .most_times_wider = 2.0f, .faces_up = 0.4f},
        {.folder = u"\\natural\\stump\\", .solid = true, .most_times_wider = 2.0f, .faces_up = 0.4f},
    };

/// Whether a name has some text in it, small or large letters.
///
/// @param name  The name, with an end.
/// @param text  The text, in small letters, with an end.
/// @return True if so.
static bool has_text(const uint16_t* name, const uint16_t* text) {
    for (; *name != 0; name++) {
        size_t i = 0;
        while (text[i] != 0 && (name[i] >= 'A' && name[i] <= 'Z' ? name[i] + ('a' - 'A') : name[i]) == text[i]) {
            i++;
        }
        if (text[i] == 0) {
            return true;
        }
    }
    return false;
}

/// By its file's name.
const WSModObjectType* wsmod_object_type_of(const uint16_t* file) {
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0] && has_text(file, MODEL); i++) {
        if (has_text(file, TYPES[i].folder) && !(TYPES[i].not_with && has_text(file, TYPES[i].not_with))) {
            return &TYPES[i];
        }
    }
    return nullptr;
}
