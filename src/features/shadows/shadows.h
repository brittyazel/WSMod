// shadows - the game's sun shadows
//
// The game renders one sun shadow map and spreads it over far more ground than its shadows reach, so they come out
// soft. This is where that gets fixed; for now it has a diagnostic that logs the constants involved.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOWS_H
#define WSMOD_SHADOWS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It is told about the game's device through d3d11_hooks.
extern const WSModFeature wsmod_shadows_feature;

#endif
