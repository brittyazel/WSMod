// outdoor_light - the light of the world's outdoors, as things are lit by it
//
// The game keeps a scene's sun and sky in one block of numbers, which it hands to its renderer. `lighting` shares them
// out anew in a copy; it says that copy here, so that what is lit elsewhere (the far land of `distance_render`) gets
// the same light. Without it the light is the game's. Only for the thread that renders. Build 16042.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_OUTDOOR_LIGHT_H
#define WSMOD_GAME_OUTDOOR_LIGHT_H

#include <stddef.h>
#include <stdint.h>

/// The size of the block with a scene's sun and sky, in floats, as far as the renderer reads it.
constexpr size_t WSMOD_SUN_BLOCK_FLOATS = 0xc4;

// What is where in it, in floats. The sky's light is nine spherical-harmonic numbers for each of the three colours;
// ways are in the camera's space.
constexpr size_t WSMOD_SUN_BLOCK_SKY = 0x00;
constexpr size_t WSMOD_SUN_BLOCK_SKY_STRIDE = 0x0c; ///< From one colour's nine to the next's.
constexpr size_t WSMOD_SUN_BLOCK_SKY_NUMBERS = 9;
constexpr size_t WSMOD_SUN_BLOCK_SUN = 0x24; ///< The sun's colour, ...
constexpr size_t WSMOD_SUN_BLOCK_HIGHLIGHT = 0x28; ///< ... that of its highlights, ...
constexpr size_t WSMOD_SUN_BLOCK_TO_SUN = 0x2c; ///< ... and the way to it.
constexpr size_t WSMOD_SUN_BLOCK_SHADOW_LIFT = 0xad; ///< How far its shadows are lifted (1: there are none).
constexpr size_t WSMOD_SUN_BLOCK_HAZE_START = 0xae; ///< Where the haze starts, in metres, and where it is complete.
constexpr size_t WSMOD_SUN_BLOCK_HAZE_END = 0xaf;
constexpr size_t WSMOD_SUN_BLOCK_SKY_HAZE = 0xb9; ///< How much of the sky the haze over it hides, 0 to 1.
constexpr size_t WSMOD_SUN_BLOCK_EDGE_START = 0xbb; ///< From where to where the detailed world fades, in metres.
constexpr size_t WSMOD_SUN_BLOCK_EDGE_END = 0xbc;
constexpr size_t WSMOD_SUN_BLOCK_UNDER_WATER = 0xbd; ///< How far the camera is under water, in metres: below 0 over it.
/// Shadows lifted by more than this: indoors.
constexpr float WSMOD_SUN_BLOCK_INDOORS = 0.5f;

/// The light.
typedef struct {
    float block[WSMOD_SUN_BLOCK_FLOATS];
    float camera[3][3]; ///< The axes of that space, in the world.
} WSModOutdoorLight;

/// Call to learn whether a light is the outdoors' of the world: its sun and sky. (Its shadow map does not tell: with
/// shadows turned off in the game's options it has none.)
///
/// @param light  The light's block, by its address in the game.
/// @return True if it is; false for a room's, and for a character's in a window.
[[nodiscard]] bool wsmod_outdoor_light_is(const void* light);

/// Call to get at a scene's outdoor light itself, as the game has it.
///
/// @param scene  The scene.
/// @return Its block.
[[nodiscard]] const float* wsmod_outdoor_light_of(const uint8_t* scene);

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
