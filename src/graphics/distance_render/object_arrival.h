// object_arrival - how solid what stands on the ground is, as it comes into reach
//
// The game draws a thing from the view distance on, by its nearest edge, and from the least size on the screen that it
// draws. With the haze gone things came up all at once there, and fading them in by distance leaves whoever stands
// still with trees they can see through. So they fade in by time: by where the player and the camera were ARRIVAL_MS
// ago. What was out of reach from there and is in reach now has come as far as the way since then says. Whoever stands
// still has everything whole after that time, and turning the camera changes nothing. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_OBJECT_ARRIVAL_H
#define WSMOD_DISTANCE_RENDER_OBJECT_ARRIVAL_H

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

/// The last viewpoints, for as long as a thing takes to come up. Zero-initialised it has none.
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

/// A thing, and from how far it is drawn.
typedef struct {
    const float* min; ///< Its box's smallest corner, in the world.
    const float* max; ///< Its largest.
    const float* centre;
    float view_distance; ///< From the player to its nearest edge, along the ground; 0 or less: from anywhere.
    float size_distance; ///< From the camera to its centre; 0 or less: from anywhere.
} WSModThing;

/// Call to learn how solid a thing is.
///
/// @param views  The viewpoints.
/// @param thing  It.
/// @return From 0, as it comes into reach, to 1.
[[nodiscard]] float wsmod_arrival(const WSModViewpoints* views, const WSModThing* thing);

#endif
