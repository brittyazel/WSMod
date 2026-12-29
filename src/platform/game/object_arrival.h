// object_arrival - how solid what stands on the ground is, as it comes into reach and leaves it
//
// The game draws a thing within the view distance, by its nearest edge, and down to a least size on the screen. With
// the haze gone things came and went all at once there, and fading them by distance leaves whoever stands still with
// trees they can see through. So they fade by time: by where the player and the camera were ARRIVAL_MS ago. What was
// out of reach from there and is in reach now is as solid as the share of the way since then that it was in reach
// for; what has left it, the same. Whoever stands still has everything whole after that time, and turning the camera
// changes nothing. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_OBJECT_ARRIVAL_H
#define WSMOD_GAME_OBJECT_ARRIVAL_H

#include "object_solid.h"

#include <stddef.h>
#include <stdint.h>

/// How long a thing takes to come up, in milliseconds.
#define WSMOD_ARRIVAL_MS 500.0

/// Where the scene was seen from, in the world.
typedef struct {
    double at_ms;
    float middle[3]; ///< The player, whom the view distance is counted from.
    float eye[3]; ///< The camera, which sizes on the screen are.
} WSModViewpoint;

/// The last viewpoints, for as long as a thing takes to come up. Zero-initialized it has none.
#define WSMOD_VIEWPOINTS 256

typedef struct {
    WSModViewpoint last[WSMOD_VIEWPOINTS]; ///< In a ring, a few milliseconds apart at least.
    size_t newest;
    size_t count;
    WSModViewpoint now;
    WSModViewpoint before; ///< ARRIVAL_MS ago; the same as now while that is not known, or the player has jumped.
    float moved; ///< How far at most either has moved since.
} WSModViewpoints;

/// Call once a frame with where the scene is seen from.
///
/// @param views  The viewpoints.
/// @param now    This one.
void wsmod_viewpoints_note(WSModViewpoints* views, const WSModViewpoint* now);

/// Call to learn how far a thing is for the view distance: from the player to its nearest edge, along the ground.
///
/// @param view  Where it is seen from.
/// @param body  It.
/// @return The distance.
[[nodiscard]] float wsmod_edge_distance(const WSModViewpoint* view, const WSModBody* body);

/// Call to learn how far a thing is for its size on the screen: from the camera to its center.
///
/// @param view  Where it is seen from.
/// @param body  It.
/// @return The distance.
[[nodiscard]] float wsmod_center_distance(const WSModViewpoint* view, const WSModBody* body);

/// Call to learn for how much of the last ARRIVAL_MS a thing was in reach, if it came nearer or went away evenly.
///
/// @param now     How far it is.
/// @param before  How far it was then.
/// @param reach   Up to where it is in reach.
/// @return The share, 0 to 1.
[[nodiscard]] float wsmod_share_in_reach(float now, float before, float reach);

/// Call to learn whether a thing is taken for part of another: what looks like one thing is often several to the game,
/// with nothing that says so.
///
/// @param body   It.
/// @param whole  The other.
/// @return True if it touches it, and is smaller, but not by much.
[[nodiscard]] bool wsmod_body_is_part(const WSModBody* body, const WSModBody* whole);

/// Call to learn how solid a thing is.
///
/// @param views          The viewpoints.
/// @param body           It.
/// @param edge_reach_m   It is drawn while its edge is nearer than this...
/// @param center_reach_m ...and its center nearer than this.
/// @return From 0, out of reach, to 1.
[[nodiscard]] float wsmod_arrival(const WSModViewpoints* views, const WSModBody* body, float edge_reach_m,
                                  float center_reach_m);

#endif
