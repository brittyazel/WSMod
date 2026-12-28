// object_reach - from how far away what stands on the ground is drawn
//
// Within the view distance everything is drawn that is large enough on the screen, as in the game.
//
// What looks like one thing is often several to the game, with nothing that says so: the tower of a windmill and its
// sails. Each has edges of its own, so they came up one after another. So a thing that is not much smaller than one it
// touches is taken for a part of it, and is within the view distance when that is. Whether it is large enough on the
// screen goes by its own size, as in the game: a cup need not be drawn for as long as the table it stands on is. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_OBJECT_REACH_H
#define WSMOD_DISTANCE_RENDER_OBJECT_REACH_H

#include "../../platform/game/object_arrival.h"

/// From how far things are drawn.
typedef struct {
    float view_m; ///< The view distance.
    float per_radius; ///< How far away a thing of 1 m radius is as small on the screen as things may be.
} WSModReach;

/// Call to learn whether a thing is part of another.
///
/// @param body   It.
/// @param whole  The other.
/// @return True if it is.
[[nodiscard]] bool wsmod_reach_is_part(const WSModBody* body, const WSModBody* whole);

/// Call to learn whether a thing is so near that it is whole whatever it is part of.
///
/// @param reach  From how far things are drawn.
/// @param views  The viewpoints.
/// @param body   It.
/// @return True if it is.
[[nodiscard]] bool wsmod_reach_is_near(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body);

/// Call to learn whether a thing is too small on the screen to be drawn, whatever it is part of.
///
/// @param reach  From how far things are drawn.
/// @param views  The viewpoints.
/// @param body   It.
/// @return True if it is, and was for as long as a thing takes to go: wsmod_reach_solid gives 0.
[[nodiscard]] bool wsmod_reach_is_too_small(const WSModReach* reach, const WSModViewpoints* views,
                                            const WSModBody* body);

/// Call to learn how solid a thing is at least, whatever it is part of: for who shows something in its place while it
/// is not there. What it is part of can come into reach later than it would by itself.
///
/// @param reach  From how far things are drawn.
/// @param views  The viewpoints.
/// @param body   It.
/// @return From 0 to 1, never more than wsmod_reach_solid gives for anything it can be part of.
[[nodiscard]] float wsmod_reach_surely(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body);

/// Call to learn how solid a thing is.
///
/// @param reach  From how far things are drawn.
/// @param views  The viewpoints.
/// @param body   It.
/// @param whole  What it is part of, or it.
/// @return From 0, out of reach, to 1.
[[nodiscard]] float wsmod_reach_solid(const WSModReach* reach, const WSModViewpoints* views, const WSModBody* body,
                                      const WSModBody* whole);

#endif
