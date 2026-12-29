// object_types.c - see object_types.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_types.h"

#include "../../utils/text.h"

#include <stddef.h>

/// The endings of files that can be read.
static constexpr uint16_t MODEL[] = u".m3";
static constexpr uint16_t BUILDING[] = u".i3";
static constexpr uint16_t FURNISHED[] = u".dgn";

/// The types; the first of a model's ending and folder decides, also that it has no stand-in. The folders are the
/// game's own.
static const WSModObjectType TYPES[] = {
        // buildings, and what else is as large: canyon walls, forts, wrecks. A few lie in the folders of trees and
        // rocks
        {.ending = BUILDING, .folder = u"art\\", .solid = true, .detailed = true},
        {.ending = FURNISHED, .folder = u"art\\structure\\", .solid = true, .detailed = true},
        // pieces of buildings: a fort's stairs and walls. Those that are small on the screen need no more than rocks do
        {.ending = MODEL, .folder = u"art\\structure\\", .solid = true},
        // the sails that stand before windmills
        {.ending = MODEL, .folder = u"\\constructed\\windmill\\", .solid = true, .detailed = true},
        // trees. Pieces of them lie about or are put together to something else, and roots lie flat: they would look
        // wrong standing up
        {.ending = MODEL, .folder = u"\\natural\\tree\\", .not_with = u"parts"},
        // what is lower than trees and seen through as they are
        {.ending = MODEL, .folder = u"\\natural\\plant\\"},
        {.ending = MODEL, .folder = u"\\natural\\bush\\"},
        {.ending = MODEL, .folder = u"\\natural\\overgrowth\\"},
        // rocks, and what is left of felled trees: solid, wide and low, and seen from above as often as not
        {.ending = MODEL, .folder = u"\\natural\\rock\\", .solid = true},
        {.ending = MODEL, .folder = u"\\natural\\stump\\", .solid = true},
        // what else there is of nature: strain, roots, logs, coral, bones, ice. Of cobwebs only the threads would be
        // left. What cannot be made simple has nothing: as pictures some 30 kinds would take the places of plants. Here
        // and below only what is seen from afar, with a view distance of 600 m what is 24 m high: most is small
        {
            .ending = MODEL, .folder = u"\\prop\\natural\\", .not_with = u"cobweb", .solid = true, .no_pictures = true,
            .least_pixels = 60.0f
        },
        // what else was built: signs, ships, tents, bridges, water towers. Wind that blows around a tower is there as a
        // model of its own
        {
            .ending = MODEL, .folder = u"\\prop\\constructed\\", .not_with = u"effects", .solid = true,
            .least_pixels = 60.0f
        },
    };

/// Whether a name has some text in it, small or large letters.
///
/// @param name  The name, with an end.
/// @param text  The text, in small letters, with an end.
/// @return True if so.
static bool has_text(const uint16_t* name, const uint16_t* text) {
    for (; *name != 0; name++) {
        size_t i = 0;
        while (text[i] != 0 && wsmod_small_letter(name[i]) == text[i]) {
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
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) {
        const WSModObjectType* type = &TYPES[i];
        if (has_text(file, type->ending) && has_text(file, type->folder)) {
            return type->not_with && has_text(file, type->not_with) ? nullptr : type;
        }
    }
    return nullptr;
}
