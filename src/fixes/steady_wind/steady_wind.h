// steady_wind - grass bends in the wind as far at any frame rate
//
// The game moves grass and small plants by a small simulation of the wind around the player (FUN_14035dbe0, build
// 16042, once a frame): what pushes them is added by the frame's time, but 8% of their speed and of their lean are lost
// in every frame, however short it is. So the more frames a second, the less they bend: at 165 about a sixth as far as
// at 30, and gusts no longer swing them (docs/research/rendering-review.md has the numbers).
//
// The 8% is one of the game's settings. While the simulation runs, this has it say what is right for the frame's time
// (wind_damping), and puts it back after, as the game saves its settings when it closes.
//
// Which frame rate's look is right the game does not say. Of those of 30 and 60, both seen in the game, that of 30 was
// liked best; that of 60 is calmer, about two thirds of the lean (2026-12-29).
//
// On by default. The file wsmod\steady_wind_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STEADY_WIND_H
#define WSMOD_STEADY_WIND_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_steady_wind_feature;

#endif
