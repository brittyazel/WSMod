// ground_squares - the squares of ground of 32 m the game has loaded around the player
//
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_GROUND_SQUARES_H
#define WSMOD_GAME_GROUND_SQUARES_H

#include <stddef.h>
#include <stdint.h>

/// Where a scene (build 16042) has which are loaded: the first column and row and those after the last (four int32_t).
constexpr size_t WSMOD_SCENE_LOADED = 0x88c;

/// Call to find a square that is loaded, on the main thread or in a job of the scene's own.
///
/// @param scene   The scene.
/// @param column  Its column (WSMOD_SQUARE_COLUMN).
/// @param row     And its row.
/// @return The square; nullptr if it is not loaded.
[[nodiscard]] const uint8_t* wsmod_ground_square(const uint8_t* scene, int32_t column, int32_t row);

#endif
