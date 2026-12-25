// outdoor_light - the light of the world's outdoors, as things are lit by it
//
// The game keeps a scene's sun and sky in one block of numbers, which it hands to its renderer. `lighting` shares them
// out anew in a copy; it says that copy here, so that what is lit elsewhere (the far land of `distance_render`) gets the
// same light. Without it the light is the game's. Only for the thread that renders. Build 16042.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_OUTDOOR_LIGHT_H
#define WSMOD_GAME_OUTDOOR_LIGHT_H

#include <stddef.h>

/// The size of the block with a scene's sun and sky, in floats, as far as the renderer reads it.
constexpr size_t WSMOD_SUN_BLOCK_FLOATS = 0xc4;

/// The light.
typedef struct {
    /// The sky's light as nine spherical-harmonic numbers a colour, 12 apart; at 0x24 the sun's colour; at 0x2c the way
    /// to it. Ways are in the camera's space.
    float block[WSMOD_SUN_BLOCK_FLOATS];
    float camera[3][3]; ///< The axes of that space, in the world.
} WSModOutdoorLight;

/// Call when the world's outdoors is lit with other light than the game's, with what it is lit with.
///
/// @param block  WSMOD_SUN_BLOCK_FLOATS floats; nullptr: it is the game's again.
void wsmod_outdoor_light_say(const float* block);

/// Call to get the light. Said light is of the last frame, with that frame's camera.
///
/// @param light  Receives it.
/// @return False outside the world.
[[nodiscard]] bool wsmod_outdoor_light_get(WSModOutdoorLight* light);

#endif
