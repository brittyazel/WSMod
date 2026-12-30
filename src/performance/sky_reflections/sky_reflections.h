// sky_reflections - the sky that things reflect is drawn ten times a second, not in every frame
//
// What reflects the sky (water, metal) reads it from a cube map: the sky drawn in six directions, with nine smaller and
// blurrier levels. The game draws all of it anew in every frame (FUN_1407cd580, build 16042): six times through the
// sky's models, and 108 draws for the levels, each into a target of its own. But the cube is in the world's directions,
// so turning the camera changes nothing in it. Only the sky itself does, and that moves slowly.
//
// So it is drawn when the last one is a tenth of a second old (cube_age). Measured in the game (2026-12-29, Wine, DXVK,
// Radeon RX 7900 XT): drawing it takes 0.45 ms of the main thread and 0.50 ms of the graphics card, and where the card
// was the limit the frame rate went from 130 to 141. In a city, where the main thread is, it made no difference that
// could be told from chance (0.25 ms of it saved, in 9.7). No difference was seen in the reflections on the sea.
//
// Experimental, on by default. The file wsmod\sky_reflections_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_REFLECTIONS_H
#define WSMOD_SKY_REFLECTIONS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_sky_reflections_feature;

#endif
