// flat_water - no black water where there are no waves
//
// The game's water shaders divide by 0 where a place has no waves (water_patch says how), and that is seen as black.
// The game's own haze mostly hides the places that have none, far out at sea; distance_render takes that haze away. The
// shaders are mended as the game has them made, so drawing with them costs nothing more.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FLAT_WATER_H
#define WSMOD_FLAT_WATER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_flat_water_feature;

#endif
