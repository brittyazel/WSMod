// tree_places - where the trees stand that far away are drawn as pictures, read from the game's map file
//
// The same .area file the ground is read from (land_file) has a part with a record for each thing that stands on the
// square. One that stands across an edge is in the files of both squares; only that of the square its place is in
// counts. Trees are what has its model in the folder of trees. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_TREE_PLACES_H
#define WSMOD_DISTANCE_RENDER_TREE_PLACES_H

#include "land_squares.h"

#include <stddef.h>
#include <stdint.h>

/// Where a tree stands, and how.
typedef struct {
    float at[3]; ///< Its model's middle, in the world.
    float turn[4]; ///< A quaternion, its last number the real one.
    float scale;
    float tint[3]; ///< Red, green and blue; 0.5 leaves it as it is.
} WSModTreePlace;

/// Told of a tree.
///
/// @param context  What came with the function.
/// @param file     Its model's file, with an end.
/// @param place    Where it stands.
typedef void WSModTreeFound(void* context, const uint16_t* file, const WSModTreePlace* place);

/// Call to go through the trees of a square.
///
/// @param file     The square's file.
/// @param size     Its size in bytes.
/// @param square   Which it is.
/// @param found    Called for each.
/// @param context  Handed to it.
void wsmod_tree_places_read(const void* file, size_t size, WSModSquare square, WSModTreeFound* found, void* context);

#endif
