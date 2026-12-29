// model_matrices - models of a sky that are turned as two angles cannot say
//
// The game makes a sky model's matrix from two angles just before it draws it: a height and a way around. The rings,
// the nebulas, and the stars also go around by themselves, so theirs are put in the place of the game's. Each is
// dropped soon after its sky is gone. Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MODEL_MATRICES_H
#define WSMOD_MODEL_MATRICES_H

#include <stdint.h>

/// Call from apply.
///
/// @return False if the game's code is not known, or could not be hooked.
[[nodiscard]] bool wsmod_model_matrices_install();

/// Call to give a model a matrix of ours for the next frames.
///
/// @param model  The model.
/// @return Where to write it, four rows of four; nullptr if there are too many (logged).
[[nodiscard]] float* wsmod_model_matrix(uint64_t model);

/// Call once a frame: lets go of those that were not given one lately.
void wsmod_model_matrices_age();

/// Call to let go of all at once: once a sky is gone another model may come to be at the address of one of its own.
void wsmod_model_matrices_drop();

#endif
