// lighting - light that comes from somewhere, and is kept above white (an experiment)
//
// Two things. The game's sky holds most of the sun's light, so a shadow is hardly darker than what is around it:
// light_balance moves that light to the sun and has lamps and rooms go by the light outdoors, as game_lights hands the
// lights to the renderer.
// And the game adds up the scene's light in B8G8R8A8_UNORM targets, which cut it off at 1, though the passes on either
// side were written for more: SkyPS lets the sky reach 1.5, and the first step of the bloom keeps light up to 4. This
// makes those targets 16-bit float (light_targets) and draws two of the game's passes with shaders of ours: the last
// colour pass (WorldPS), where bright colours are rolled off smoothly below 1 with their hue kept
// (highlight_start_percent), and the bloom's first step (Downsample1_2PS#1), which decides how bright the light may be
// that the bloom gets (bloom_limit_percent). While the file wsmod\lighting_off is there the lights are the game's and
// both cut off at 1 as it does, to compare. debug_tune reads the settings from a file while the game runs (tune_file).
// debug_show_clipped paints the light 8 bits would cut off, debug_log_clipped logs how much of the picture it is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_H
#define WSMOD_LIGHTING_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_lighting_feature;

#endif
