// body_box - the box around a character's body, in the world. Pure C (host-testable).
//
// A model has a box around its body in the animations it plays, in its own space. This turns it into one along the
// world's axes.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BODY_BOX_H
#define WSMOD_BODY_BOX_H

/// Call to get the box around a body along the world's axes.
///
/// @param min        The body's box in the model's space: its smallest corner.
/// @param max        Its largest.
/// @param matrix     The model's matrix to the world (row vectors, the place in the last row).
/// @param margin_m   How much larger to make it on every side: for what the character holds, and its gestures.
/// @param world_min  Receives the smallest corner.
/// @param world_max  Receives the largest.
/// @return False if the body's box is not one (empty, or not numbers): nothing is written.
[[nodiscard]] bool wsmod_body_box(const float min[3], const float max[3], const float matrix[4][4], float margin_m,
                                  float world_min[3], float world_max[3]);

#endif
