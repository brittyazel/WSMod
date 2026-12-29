// model_sizes - how large models are that were read before
//
// There are over a thousand models around a place that are too small to have a stand-in. Their sizes are remembered, so
// that none of them takes the number of a kind (kind_list) or is read for each of its objects. Only on the thread that
// reads the map. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_SIZES_H
#define WSMOD_LOD_MODEL_SIZES_H

#include <stdint.h>

/// Call to work a number out of a model's name that no other has, as good as surely.
///
/// @param name  Its file, with an end; it does not matter how large its letters are.
/// @return It; not 0.
[[nodiscard]] uint64_t wsmod_model_mark(const uint16_t* name);

/// Call to look a model's size up.
///
/// @param mark    Its mark.
/// @param radius  Receives the radius of the sphere around it (wsmod_stand_in_radius), in meters.
/// @return False if it is not known.
[[nodiscard]] bool wsmod_model_radius(uint64_t mark, float* radius);

/// Call to remember a model's size.
///
/// @param mark    Its mark.
/// @param radius  The radius; 0 if its file cannot be read.
void wsmod_model_radius_note(uint64_t mark, float radius);

#endif
