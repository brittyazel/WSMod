// sky_suns - the suns in the sky made to shine, and which skies are a painted picture
//
// A sky's sun is a model of its own, like its stars, moons and clouds (build 16042). The game works out where each
// stands and what colour it has for the time of day (FUN_1407d3560), and draws them into the light: a colour of 1 at
// most, made for a picture that cut off there, so that by day the sun is hardly brighter than the sky round it. Here
// its colour is multiplied once the game has set it: with light kept above white the bloom makes it shine. Suns are
// told by their files' names (game/sky_models); some skies have three.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_SKY_SUNS_H
#define WSMOD_LIGHTING_SKY_SUNS_H

#include <stdint.h>

/// What a sky was found to have.
typedef struct {
    unsigned suns;
    /// Among its models is a picture painted on a dome, which looks coarse without some haze over it: Celestion's sky
    /// is the canopy of a forest.
    bool painted;
} WSModSkyFound;

/// Call each time the game has worked a sky out for the time of day.
///
/// @param sky    The sky's models and where they stand (FUN_1407d3560's first argument).
/// @param times  How many times as bright its suns are.
/// @return What it has.
WSModSkyFound wsmod_sky_suns_brighten(uint8_t* sky, float times);

#endif
