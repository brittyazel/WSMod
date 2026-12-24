// sun_direction - the world's shadows cast another way (a trial)
//
// The game casts the shadows of the sun and of the moon one way, at any hour and in every zone. While the file
// wsmod\sun_direction.txt is there they are cast as it says: "45 45" is the game's own way, how high the sun stands and
// where it is round the horizon, in degrees; "day 120" has it cross the sky and the moon after it, a day in 120
// seconds; "clock" does so by the world's own time; "sky" takes them from the sun that is seen, or the moon (sky_disc).
// Only the shadows turn, and what goes by them (sunbeams): the light on things stays where the zone has it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SUN_DIRECTION_H
#define WSMOD_SUN_DIRECTION_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_sun_direction_feature;

#endif
