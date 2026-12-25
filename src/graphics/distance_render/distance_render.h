// distance_render - distant mountains instead of a wall of haze (an experiment)
//
// In the game the world fades into the colour of the sky up to the view distance, under a haze that is complete soon
// after, and behind it there are only the land's shapes, filled with the sky's colours. This takes the haze and the
// fade away (haze, haze_hook), and draws the land behind the view distance in its own colours (far_land). What stands
// on the land still ends at the view distance.
//
// While wsmod\distance_render_off is there, all of it is the game's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_H
#define WSMOD_DISTANCE_RENDER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_distance_render_feature;

#endif
