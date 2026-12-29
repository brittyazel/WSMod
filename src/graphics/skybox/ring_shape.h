// ring_shape - Nexus's inner ring made whole
//
// The game's model of it (Sky_Algoroc_Ring_001) is a band all around the viewer, 1.6 degrees wide on one side and 14 on
// the other, and painted on the narrow half only: turned, it would be gone half of the time. Its points are changed as
// it is loaded, before they go to the graphics card: painted all around, and as wide everywhere. The pictures on the
// other two rings are stopped here too.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_RING_SHAPE_H
#define WSMOD_RING_SHAPE_H

#include <stddef.h>
#include <stdint.h>

/// How wide it is made, in degrees.
#define WSMOD_INNER_RING_DEGREES 7.0f

/// What it stands at right angles to in its own axes.
extern const float WSMOD_INNER_RING_AXIS[3];

/// Call from apply, before the game loads a sky.
///
/// @return False if the game's code is not known or the hook fails: the ring stays as it is.
[[nodiscard]] bool wsmod_ring_shape_install();

/// Stops the picture on a ring from sliding along it, which the game's two layers do in opposite directions, at speeds
/// of their own. Lasts until the game loads the model again.
///
/// @param model  The ring.
/// @return False if its data cannot be read yet.
[[nodiscard]] bool wsmod_ring_stop_picture(uint64_t model);

/// Changes the points.
///
/// @param points  They: 24 bytes each, the place first (three 16-bit numbers), how solid it is at 15, and the place in
///                the picture at 20 (two 16-bit floats; the second goes from 0.5 to 1 across the band).
/// @param count   How many.
void wsmod_ring_shape(uint8_t* points, size_t count);

#endif
