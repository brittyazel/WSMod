// object_types - which kinds of the game's objects have stand-ins far away, and what sets them apart
//
// Everything else is the same for all: their files are read, and their stand-ins made, chosen and drawn, by the same
// code. A new type is a row in the table. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_OBJECT_TYPES_H
#define WSMOD_LOD_OBJECT_TYPES_H

#include <stdint.h>

/// A type of objects.
typedef struct {
    const uint16_t* ending; ///< Of its models' files: that of models, or of buildings (building_shape).
    const uint16_t* folder; ///< What the name of its models' files has in it, in small letters.
    const uint16_t* not_with; ///< What it does not have in it; nullptr: anything goes.
    /// Its stand-ins are simple shapes (simple_shape), but for models that cannot be made one; else, and for those,
    /// pictures (model_pictures).
    bool solid;
    bool detailed; ///< These are finer than others': straight edges and thin parts show what is missing.
    float most_times_wider; ///< As a picture: what is wider to one side than so many times its height has none.
    float faces_up; ///< As a picture: how much it faces up, against how much it faces out, for its light.
} WSModObjectType;

/// Call to learn what type an object is of.
///
/// @param file  Its model's file, with an end.
/// @return The type, or nullptr if it is to have no stand-in.
[[nodiscard]] const WSModObjectType* wsmod_object_type_of(const uint16_t* file);

#endif
