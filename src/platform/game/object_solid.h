// object_solid - how solid the game draws an object
//
// Who has the game's objects fade in and out says how here, and who draws something else in an object's place while
// that is not there asks. Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_OBJECT_SOLID_H
#define WSMOD_GAME_OBJECT_SOLID_H

/// The room an object takes, in the world.
typedef struct {
    float min[3]; ///< Its box's smallest corner.
    float max[3]; ///< Its largest.
    float centre[3]; ///< Of the sphere around it.
    float radius;
} WSModBody;

/// Tells how solid an object is at least: it can be more, not less.
///
/// @param body  The room it takes.
/// @return From 0, not drawn, to 1.
typedef float WSModObjectSolid(const WSModBody* body);

/// Call from a feature's apply to be the one who tells.
///
/// @param solid  The function that tells.
void wsmod_object_solid_tell(WSModObjectSolid* solid);

/// Call to learn how solid the game draws an object at least.
///
/// @param body  The room it takes.
/// @return From 0 to 1; 1 if nobody tells: it is taken to be there.
[[nodiscard]] float wsmod_object_solid(const WSModBody* body);

#endif
