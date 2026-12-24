// light_balance - how much of the light comes from the sun and the lamps, and how much from everywhere
//
// The game's skies hold much of the sun's light: they are brightest from where it is, and a shadow takes none of that
// away. Measured in Celestion (2026-12-23): the sun 0.26, the sky 0.64 on average, 1.15 on what faces the sun and 0.45
// on what faces away, so that a shadow is only about a tenth darker than the ground around it.
//
// This moves light from the sky to the sun. What a light source where the sun is would have added to the sky is taken
// out of it, all or some, then the rest of the sky is dimmed; and the sun gets what a surface facing it has lost. So
// what the sun shines on stays about as bright, and what it does not gets darker, down to what is left of the sky. Each
// colour is worked out on its own, so the sun gets the colour of what was taken. Lamps are strongest in
// the darkest night and weakest under the brightest sun, and reach further.
//
// Both work on copies of the blocks in which the game hands a light to its renderer (build 16042). Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_LIGHT_BALANCE_H
#define WSMOD_LIGHTING_LIGHT_BALANCE_H

#include <stddef.h>

/// How the light is shared out.
typedef struct {
    float sun_from_sky; ///< The share of the sky's sunward light that the sun gets, 0 to 1.
    float moon_saturation; ///< How much of its colour the moonlight keeps, 0 (grey) to 1.
    float sky; ///< The share of the rest of the sky's light that stays, 0 to 1.
    float sky_night; ///< And of that at night, but never less than 0.43.
    bool fog_to_view; ///< The haze goes by the view distance.
    float sky_haze; ///< How much of the sky the haze over it hides by day at least, 0 to 1.
    float sun_shine; ///< How many times as bright the suns in the sky are.
    float room_night; ///< How many times as strong the light of a room itself is at night.
    float room_day; ///< And by day.
    float lamp_night; ///< How many times as strong lamps are at night.
    float lamp_day; ///< And by day.
    float lamp_reach; ///< How many times as far lamps reach.
} WSModLightBalance;

/// The size of the block with a scene's sun and sky, in floats, as far as the renderer reads it.
constexpr size_t WSMOD_SUN_BLOCK_FLOATS = 0xc4;
/// The size of a lamp's block, in bytes.
constexpr size_t WSMOD_LAMP_BLOCK_BYTES = 0xb8;

/// Call to learn how much of a day it is by a scene's light.
///
/// @param block  A scene's block as the game has it, not changed.
/// @return 0 at night, 1 by day, and in between at dusk and dawn.
[[nodiscard]] float wsmod_daylight(const float block[WSMOD_SUN_BLOCK_FLOATS]);

/// Call to share a scene's light out anew. The darker it is the less the sun gets, nothing at night: the light is the
/// moon's then, a strong blue that made leaves a flat one, so it also loses some of its colour. Only blue light does:
/// many zones have a sun as dim as that all day, golden or orange or green, and it keeps its colour. Where shadows are
/// lifted (indoors, where the game's "sun" is a light from straight above that nothing casts a shadow in) nothing is
/// changed.
///
/// @param block    A copy of the block; changed.
/// @param balance  How.
void wsmod_balance_sun(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance);

/// Call to dim a room's own light, most at night: the game's is the same day and night, in Celestion at noon brighter
/// than the shade outside, and at midnight nearly twice as bright as the ground there.
///
/// @param block    A copy of the room's block; changed: what comes from above, from all around, and its highlights.
/// @param balance  How.
/// @param day      How much of a day it is outside (wsmod_daylight).
void wsmod_balance_room(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance, float day);

/// Call to learn how far a scene's haze is the ordinary one over distant things, not a fog that belongs to the place (a
/// storm, a swamp, an ice cave, the fogs a player can buy for a house), which is much thicker.
///
/// @param block  The scene's block as the game has it, not changed.
/// @return 1 for the ordinary one, 0 for a fog, for haze indoors and for none; in between where one turns into the
///         other.
[[nodiscard]] float wsmod_haze_is_ordinary(const float block[WSMOD_SUN_BLOCK_FLOATS]);

/// Call to move a scene's haze away by the view distance, as far as it is the ordinary one (wsmod_haze_is_ordinary):
/// far enough that where the world stops being drawn it hides about a tenth, whatever that distance is. It is never
/// brought nearer than the game's. That under water, and the fade that hides the edge of the drawn world, stay.
///
/// @param block    A copy of the block; changed.
/// @param balance  How.
void wsmod_balance_fog(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance);

/// Call to have at least some haze over the sky by day (at night it would hide the stars): a blurred picture of it
/// without what is painted on it (clouds, a forest's canopy), which softens that. Some zones have none of their own.
///
/// @param block    A copy of the block; changed.
/// @param balance  How.
void wsmod_balance_sky_haze(float block[WSMOD_SUN_BLOCK_FLOATS], const WSModLightBalance* balance);

/// Call to change how strong a lamp is and how far it reaches, that if it shines from a point (not one that lights a
/// box evenly). It is made stronger only up to full brightness: a lamp the game has that bright stays the game's, its
/// reach too, and one that comes near it gets part of both.
///
/// @param block     A copy of its block, aligned as floats; changed.
/// @param strength  How many times as strong it is.
/// @param reach     How many times as far it reaches.
void wsmod_balance_lamp(unsigned char block[WSMOD_LAMP_BLOCK_BYTES], float strength, float reach);

/// Call to learn the sky's light on a surface, as the game's shaders work it out.
///
/// @param block   The block.
/// @param colour  0: red, 1: green, 2: blue.
/// @param normal  The way the surface faces, of length 1, in the block's space (the camera's).
/// @return The light.
[[nodiscard]] float wsmod_sky_light(const float block[WSMOD_SUN_BLOCK_FLOATS], unsigned colour, const float normal[3]);

#endif
