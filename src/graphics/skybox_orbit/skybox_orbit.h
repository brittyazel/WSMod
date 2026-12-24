// skybox_orbit - a sky that goes round: the sun, the moon and Nexus's rings, a planet, the stars and nebulas
//
// The game's sun comes up, stops and goes down again on one side, and its moon is up by day; its stars stand still.
// Here each goes round on a circle of its own (orbit.h), with an even day and night, and Algoroc's nebulas are smoothed
// (galaxy.h) and Nexus's rings made whole (ring_shape.h). Which way the light comes from is said to
// platform/game/sky_light: shadows and sunbeams follow it if they are on.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKYBOX_ORBIT_H
#define WSMOD_SKYBOX_ORBIT_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_skybox_orbit_feature;

#endif
