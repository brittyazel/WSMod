// game_model - what parallel_poses reads of the game's model instances (class C_140b63970, build 16042)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_GAME_MODEL_H
#define WSMOD_PARALLEL_POSES_GAME_MODEL_H

#include <stdint.h>

/// Call to ask whether the game's bone lookup would evaluate the model's pose now: its own test, the model's +0x578
/// (set to the pose's stamp when the pose is evaluated for the lookup's flags) behind its scene's +0xe0. A lookup
/// that finds it false reads the bones as they are.
///
/// @param model  The model.
/// @return Whether a lookup would evaluate it; false while it has no scene (being taken down: nothing to evaluate).
[[nodiscard]] bool wsmod_game_model_lookup_would_evaluate(const uint8_t* model);

#endif
