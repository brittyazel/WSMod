// outside_only - leaves out what nobody sees of a building from outside
//
// A building's outside has walls that go on under its roof, floors, and the backs of what is nailed on. Close to the
// surface above them they came through it once both were made simple (a white wall in the middle of a windmill's brown
// roof), and they took triangles from what is seen. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_OUTSIDE_ONLY_H
#define WSMOD_LOD_OUTSIDE_ONLY_H

#include "model_shape.h"

/// Call to take the triangles out of a shape that are hidden from all around, from a little below to right above. Those
/// too small to be sure of stay, and so do parts with holes, which hide nothing either. Its size stays what it was.
///
/// @param shape  The shape; left as it is if there is no memory.
void wsmod_outside_only(WSModModelShape* shape);

#endif
