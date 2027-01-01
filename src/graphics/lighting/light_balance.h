// light_balance - how much of the light comes from the sun and the lamps, and how much from everywhere
//
// The game's skies hold much of the sun's light: they are brightest from where it is, and a shadow takes none of that
// away. Measured in Celestion (2026-12-23): the sun 0.26, the sky 0.64 on average, 1.15 on what faces the sun, and 0.45
// on what faces away, so that a shadow is only about a tenth darker than the ground around it.
//
// This moves light from the sky to the sun. What a light source where the sun is would have added to the sky is taken
// out of it, all or some; and the sun gets what a surface facing it has lost. So what the sun shines on stays about as
// bright, and what it does not gets darker, down to what is left of the sky. At night a bright sky is dimmed too. Each
// color is worked out on its own, so the sun gets the color of what was taken.
//
// `skybox` puts the sun elsewhere and leaves the sky's light as it is, brightest from where the game had the sun. So
// the light is taken there, and the sun gets as much less of it as skybox made it weaker: the shade is as dark as with
// the game's sun. (Taken where the sun is, there was hardly any in the afternoon: Celestion's shade was at 0.88 of the
// sunlit ground at 16 h, now 0.71, with the game's sun 0.74.)
//
// Lamps and rooms go by the light there is outdoors, not by the hour: a lamp is as strong as the ground can take without
// losing its detail, and a room that is brighter than the shade outside comes nearer to that.
//
// Both work on copies of the blocks in which the game hands a light to its renderer (build 16042). Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_LIGHT_BALANCE_H
#define WSMOD_LIGHTING_LIGHT_BALANCE_H

#include "../../platform/game/outdoor_light.h"

#include <stddef.h>

/// How the light is shared out.
typedef struct {
    float sun_from_sky; ///< The share of the sky's sunward light that the sun gets, 0 to 1.
    float moon_saturation; ///< How much of its color the moonlight keeps, 0 (gray) to 1.
    float sky_haze; ///< How much of the sky the haze over it hides by day at least, 0 to 1.
    float room_to_shade; ///< How far a room brighter than the shade outdoors comes down to that, 0 to 1.
    float ground_most; ///< The most light a lamp may bring the ground to, with what is on it already: 1 for white.
    float lamp_most; ///< How many times as strong a lamp is at most.
    float lamp_least; ///< And at least, however bright the ground is.
    float lamp_reach; ///< How many times as far lamps reach.
} WSModLightBalance;

/// The light on level ground outdoors, red, green, and blue, as most materials give it back.
typedef struct {
    float open[3]; ///< Of the sky and of the sun or moon.
    float shade[3]; ///< Of the sky alone.
} WSModGroundLight;

/// Where the game had a sun that was moved.
typedef struct {
    float to_sun[3]; ///< The way to it, of length 1, in the block's space (the camera's).
    float strength; ///< How much of its light it has kept, 0 to 1.
} WSModGamesSun;

/// The size of a lamp's block, in bytes.
constexpr size_t WSMOD_LAMP_BLOCK_BYTES = 0xb8;

/// Call to learn how much of a day it is by a scene's light alone, where the clock does not tell: in a sky of a
/// single mood, light or dark. It goes by the light on what faces the sun, so it holds only for a sun that stands where
/// the game has it: with skybox's, across the sky in the afternoon, Celestion was as dark as at night from 14 on.
///
/// @param block  A scene's block as the game has it, not changed.
/// @return 0 at night, 1 by day, and in between at dusk and dawn.
[[nodiscard]] float wsmod_daylight(const float block[WSMOD_SUN_BLOCK_FLOATS]);

/// Call to share a scene's light out anew. The darker it is the less the sun gets, nothing in the dark. At night the
/// sky is dimmed, and the light is the moon's, a strong blue that made leaves a flat one, so it loses some of its
/// color. Only blue light does: some suns are golden or orange or green at that hour too. Its highlights go with it. A
/// place that is always dark has no night, and is not dimmed. Where shadows are lifted (indoors, where the game's "sun"
/// is a light from straight above that nothing casts a shadow in) nothing is changed.
///
/// @param block    A copy of the block; changed.
/// @param balance  How.
/// @param day      How much of a day it is, 0 to 1.
/// @param night    How much of a night it is, 0 to 1: with `day` 1 together, or both 0 in a place that is always dark.
/// @param games    Where the game had the sun; nullptr: where it is.
void wsmod_balance_sun(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, float day,
                       float night, const WSModGamesSun* games);

/// Call to learn the light on level ground: with the outdoors' block, or with a room's, on its floor.
///
/// @param block  The block.
/// @param up     The way up, of length 1, in the block's space (the camera's).
/// @return It.
[[nodiscard]] WSModGroundLight wsmod_ground_light(const float block[WSMOD_SUN_BLOCK_FLOATS], const float up[3]);

/// Call to dim a room's own light if its floor has more than the shade outdoors: the game's is the same day and night, in
/// Celestion at noon brighter than the shade outside, and at midnight more than twice as bright. One that is darker
/// stays as it is.
///
/// @param block    A copy of the room's block; changed: what comes from above, from all around, and its highlights.
/// @param balance  How.
/// @param up       The way up, as wsmod_ground_light takes it.
/// @param ground   The light outdoors.
/// @return How many times as strong it is now, at most 1.
float wsmod_balance_room(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, const float up[3],
                         const WSModGroundLight* ground);

/// Call to have at least some haze over the sky by day (at night it would hide the stars): a blurred picture of it
/// without what is painted on it (clouds, a forest's canopy), which softens that. Some zones have none of their own.
///
/// @param block    A copy of the block; changed.
/// @param balance  How.
/// @param day      How much of a day it is, 0 to 1.
/// @param painted  How much of the sky is painted, 0 to 1: less while one turns into another.
void wsmod_balance_sky_haze(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, float day,
                            float painted);

/// Call to change how strong a lamp is and how far it reaches, that if it shines from a point (not one that lights a
/// box evenly). It is as strong as brings none of the ground's colors past the most: bright grass is nearly pure green,
/// and lost all its detail under a lamp in Celestion that was made stronger. So the brighter the ground is, or the lamp,
/// the weaker it gets.
///
/// @param block    A copy of its block, aligned as floats; changed.
/// @param balance  How.
/// @param ground   The light outdoors.
void wsmod_balance_lamp(unsigned char block[WSMOD_LAMP_BLOCK_BYTES], const WSModLightBalance* balance,
                        const WSModGroundLight* ground);

/// Call to learn the sky's light on a surface, as the game's shaders work it out.
///
/// @param block   The block.
/// @param color   0: red, 1: green, 2: blue.
/// @param normal  The way the surface faces, of length 1, in the block's space (the camera's).
/// @return The light.
[[nodiscard]] float wsmod_sky_light(const float block[WSMOD_SUN_BLOCK_FLOATS], unsigned color, const float normal[3]);

#endif
