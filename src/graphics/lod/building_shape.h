// building_shape - reads the shape of a building
//
// The game has buildings, and much that is as large, canyon walls and forts, in files of their own (.i3): one with the
// materials, in one look or several, and one for each of its parts, of which one is what is seen from outside. Only
// that is read. What comes out is a shape as a model's (model_shape). Some buildings are placed by a third kind of file
// (.dgn), which has the building's name and what is put into its rooms. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_BUILDING_SHAPE_H
#define WSMOD_LOD_BUILDING_SHAPE_H

#include "model_shape.h"

#include <stddef.h>
#include <stdint.h>

/// Call to learn which building a file that places one with its furniture is of.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param out   Receives the name of the building's file.
/// @return False if it is not such a file, or broken.
[[nodiscard]] bool wsmod_building_furnished(const void* file, size_t size, uint16_t out[WSMOD_MODEL_NAME_MAX]);

/// Call to learn the name of the file that has a building's outside.
///
/// @param file  The building's file.
/// @param size  Its size in bytes.
/// @param name  Its name, with an end.
/// @param out   Receives the other's.
/// @return False if it is not such a file, or nothing of it is seen from outside.
[[nodiscard]] bool wsmod_building_outside(const void* file, size_t size, const uint16_t* name,
                                          uint16_t out[WSMOD_MODEL_NAME_MAX]);

/// Call to read a building.
///
/// @param file          The building's file.
/// @param size          Its size in bytes.
/// @param outside       The file of its outside.
/// @param outside_size  Its size.
/// @param look          Which look it has (WSModModelPlace); one it does not have is the first.
/// @param out           Receives the shape; give it to wsmod_model_shape_free.
/// @return False if they are not such files, or broken; there is nothing to free then.
[[nodiscard]] bool wsmod_building_shape_read(const void* file, size_t size, const void* outside, size_t outside_size,
                                             uint32_t look, WSModModelShape* out);

#endif
