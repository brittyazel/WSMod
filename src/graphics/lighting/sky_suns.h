// sky_suns - the suns in the sky made to shine, and which skies are a painted picture
//
// A sky's sun is a model of its own, like its stars, moons and clouds (build 16042). The game works out where each
// stands and what colour it has for the time of day (FUN_1407d3560), and draws them into the light: a colour of 1 at
// most, made for a picture that cut off there, so that by day the sun is hardly brighter than the sky round it. Here
// its colour is multiplied once the game has set it: with light kept above white the bloom makes it shine. Suns are
// told by their files' names; some skies have three. Pure C (host-testable): it reads the names through a function it
// is given, which must bear any address: a model is there before what it was loaded from is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_SKY_SUNS_H
#define WSMOD_LIGHTING_SKY_SUNS_H

#include <stddef.h>
#include <stdint.h>

/// Call to know whether a sky's model is a sun.
///
/// @param name  Its file's name, 16-bit characters. May be nullptr.
/// @return True for the game's suns (Art\Sky\Celestial\Sky_Celestial_...Sun...); not for moons and glares.
[[nodiscard]] bool wsmod_sky_is_sun(const uint16_t* name);

/// Call to know whether a sky's model is a picture painted on a dome, which looks coarse without some haze over it.
///
/// @param name  Its file's name, 16-bit characters. May be nullptr.
/// @return True for Celestion's, whose sky is the canopy of a forest.
[[nodiscard]] bool wsmod_sky_is_painting(const uint16_t* name);

/// Copies memory.
///
/// @param address  Where it is: any number.
/// @param out      Receives it.
/// @param size     How many bytes.
/// @return False if not all of it can be read.
typedef bool WSModSkyRead(uint64_t address, void* out, size_t size);

/// What a sky was found to have.
typedef struct {
    unsigned suns;
    bool painted; ///< A painting is among its models.
} WSModSkyFound;

/// Call each time the game has worked a sky out for the time of day.
///
/// @param sky    The sky's models and where they stand (FUN_1407d3560's first argument).
/// @param times  How many times as bright its suns are.
/// @param read   Reads the names.
/// @return What it has.
WSModSkyFound wsmod_sky_suns_brighten(uint8_t* sky, float times, WSModSkyRead* read);

#endif
