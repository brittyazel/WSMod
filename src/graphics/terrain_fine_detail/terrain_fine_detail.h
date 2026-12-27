// terrain_fine_detail - sharper ground up close
//
// The game stretches each of its ground textures over 1 to 128 m (WorldLayer.tbl's MetersPerTextureTile), so near the
// camera one texel spans many pixels and the ground looks blurred next to models and buildings, whose textures are
// the same size but cover far less. The textures are already loaded whole and filtered at 16x anisotropy (seen with
// frame_probe's detail capture, 2026-12-17), so nothing in the game's settings makes them sharper.
//
// When the game makes one of its terrain shaders (LandPS), this makes it again with land_patch's detail reads in it
// and keeps that on the game's shader; each terrain draw is then made with it. Detail is added only where the
// ground is close enough to be blurred, and only its fine grain, so distant ground, the textures' colours and where
// each one shows are as they were. While the file wsmod\terrain_fine_detail_off is there, the game's own shaders draw.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TERRAIN_FINE_DETAIL_H
#define WSMOD_TERRAIN_FINE_DETAIL_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_terrain_fine_detail_feature;

#endif
