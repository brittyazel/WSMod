// shadow_reach - whether a box, or the shadow it casts, can be in the camera's view. Pure C (host-testable).
//
// The game's sun never moves, so a shadow falls from its caster along one fixed direction: where it can land is the
// space the caster's box passes through along that direction.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_SHADOW_REACH_H
#define WSMOD_PARALLEL_POSES_SHADOW_REACH_H

/// Call to test a box moved along a line against a frustum: the space it passes through is out of view if it is wholly
/// outside one plane (so a space called in view may still be just outside a corner).
///
/// @param planes     The six planes, normals outwards (inside: normal . point + distance <= 0).
/// @param min        The box's smallest corner.
/// @param max        Its largest corner.
/// @param direction  The line's direction, a unit vector.
/// @param length     How far it moves: 0 for the box alone, INFINITY for no end.
/// @return Whether some of it may be in view.
[[nodiscard]] bool wsmod_shadow_reach_in_view(const float planes[6][4], const float min[3], const float max[3],
                                              const float direction[3], float length);

#endif
