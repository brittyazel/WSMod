// sky_models - the models a sky is made of, and what they are by their files' names
//
// A sky's sun, moons, stars, rings, and clouds are models of their own (build 16042), in an array that each sky has.
// The game sets where each stands and its color for the time of day (game/sky_set). What one of them is, only the
// name of its file tells (game/sky_things). Names are read safely: a model is there before what it was loaded from is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SKY_MODELS_H
#define WSMOD_GAME_SKY_MODELS_H

#include <stddef.h>
#include <stdint.h>

/// A model's place in the array: the model (a pointer, nullptr until it is loaded) at 0, then its height and way around
/// in degrees, and its color (four floats, the last how solid it is).
constexpr size_t WSMOD_SKY_MODEL_BYTES = 0x20;
constexpr size_t WSMOD_SKY_MODEL_ANGLES = 0x08;
constexpr size_t WSMOD_SKY_MODEL_COLOR = 0x10;
constexpr size_t WSMOD_SKY_MODEL_ALPHA = 0x1c;

/// Call to get at a sky's models.
///
/// @param sky    The sky.
/// @param count  Receives how many there are; 0 if there is no array.
/// @return The first one's place, WSMOD_SKY_MODEL_BYTES from the next; nullptr if there is none, or the count is not
///         believed.
[[nodiscard]] uint8_t* wsmod_sky_models(const uint8_t* sky, uint64_t* count);

/// Room for a file's name.
constexpr size_t WSMOD_MODEL_NAME_SIZE = 260;

/// Call to read the name of the file a model was loaded from. Any address does.
///
/// @param model  The model.
/// @param name   Receives it, in lower case.
/// @return False if it cannot be read: it may not be loaded yet.
[[nodiscard]] bool wsmod_model_name(uint64_t model, char name[WSMOD_MODEL_NAME_SIZE]);

/// The same for what a model is loaded from, which may be there before any model is.
///
/// @param resource  It.
/// @param name      Receives the name, in lower case.
/// @return False if it cannot be read.
[[nodiscard]] bool wsmod_model_file_name(uint64_t resource, char name[WSMOD_MODEL_NAME_SIZE]);

/// The same for a name itself, wherever the game keeps it.
///
/// @param text  Where it is: letters of 16 bits up to a zero.
/// @param name  Receives it, in lower case.
/// @return False if it cannot be read, or is too long.
[[nodiscard]] bool wsmod_file_name_text(uint64_t text, char name[WSMOD_MODEL_NAME_SIZE]);

#endif
