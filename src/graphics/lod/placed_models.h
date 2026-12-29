// placed_models - where the objects stand that have stand-ins far away, read from the game's map file
//
// The same .area file the ground is read from has a part with a record for each thing that stands on the
// square. One that stands across an edge is in the files of both squares; only that of the square its place is in
// counts. object_types says which have one. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_PLACED_MODELS_H
#define WSMOD_LOD_PLACED_MODELS_H

#include "object_types.h"

#include "../../platform/game/land_squares.h"

#include <stddef.h>
#include <stdint.h>

/// Where an object stands, and how.
typedef struct {
    float at[3]; ///< Its model's middle, in the world.
    float turn[4]; ///< A quaternion, its last number the real one.
    float scale;
    float tint[3]; ///< Red, green, and blue; 0.5 leaves it as it is.
    uint32_t look; ///< A building's, if it comes in several: a number worked out of its name; 0: the first.
    const WSModObjectType* type;
} WSModModelPlace;

/// Told of an object.
///
/// @param context  What came with the function.
/// @param file     Its model's file, with an end.
/// @param place    Where it stands.
typedef void WSModModelFound(void* context, const uint16_t* file, const WSModModelPlace* place);

/// Call to go through the objects of a square that have stand-ins.
///
/// @param file     The square's file.
/// @param size     Its size in bytes.
/// @param square   Which it is.
/// @param found    Called for each.
/// @param context  Handed to it.
void wsmod_placed_models_read(const void* file, size_t size, WSModSquare square, WSModModelFound* found, void* context);

#endif
