// lod - cheap stand-ins for the game's objects far away
//
// The game has no simpler versions of its models: one costs the same however far away it is, so it draws none behind
// the view distance. This has them there as flat pictures or simple shapes, made while the game runs of the player's
// own game files. All types of objects go the same way (object_types has what sets them apart). They stand on
// distance_render's land, and are drawn when that is (game/far_view).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_H
#define WSMOD_LOD_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_lod_feature;

#endif
