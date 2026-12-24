// square_limits - how many plants one square of ground gets and how big they may get together, and switching between
// the game's numbers and ours
//
// The job that grows a square's plants (FUN_140381970, build 16042) puts them all in one mesh and stops at the first
// plant that would take it past 16,384 vertices or 65,536 indices. Both limits are numbers in two compare
// instructions, and nothing else depends on them: the buffers are made to the size of the result, and the draw takes
// 32-bit counts. The mesh's indices are 16 bits, so the vertices can go to 65,535 and no further.
//
// Simulated on the game's maps (2026-12-23): with the game's limits 69% (Eastern) and 66% (Western) of the plants its
// data asks for are grown, with these 98% and 99%. The index limit is what matters most: with only the vertex limit
// raised it is 71% and 70%.
//
// Before that, the job works out how often it tries to place a plant: 16 times the highest density of the square's
// plant sets, at most 8,000 (halved or quartered by a lower clutter density setting). Here that 16 becomes a number
// that can be changed while the game runs. Each try draws its random numbers in the same order, so more tries add
// plants after the ones that were there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_SQUARE_LIMITS_H
#define WSMOD_FOLIAGE_SQUARE_LIMITS_H

#include <stdint.h>

/// The game's limits: the most vertices and indices of a square's plants.
constexpr uint32_t WSMOD_SQUARE_GAME_VERTICES = 0x4000;
constexpr uint32_t WSMOD_SQUARE_GAME_INDICES = 0x10000;
/// The raised limits.
constexpr uint32_t WSMOD_SQUARE_RAISED_VERTICES = 0xffff;
constexpr uint32_t WSMOD_SQUARE_RAISED_INDICES = 0x60000;

/// What the game multiplies the density with to get its tries; a density factor is a number of these sixteenths.
constexpr uint32_t WSMOD_SQUARE_GAME_SIXTEENTHS = 16;

/// Call once at start-up: checks the game's code, and raises the limits and the density unless the off switch is there.
///
/// @param density_percent  How many plants, in percent of the game's (100 to 700).
/// @return False if the game's code is not the build this knows or cannot be written (logged): nothing is changed,
///         and wsmod_square_limits_frame must not be called.
[[nodiscard]] bool wsmod_square_limits_start(uint32_t density_percent);

/// Call each frame on the main thread, just before the game works out which squares of a scene have plants: looks for
/// the off switch, and when it or the density changed, puts the other numbers in and has the scene's squares grown
/// again.
///
/// @param scene            The scene.
/// @param now_ms           The time now, in milliseconds (GetTickCount64).
/// @param density_percent  How many plants, in percent of the game's (100 to 700).
void wsmod_square_limits_frame(uint8_t* scene, uint64_t now_ms, uint32_t density_percent);

/// Call on the main thread to learn the density the squares are grown with now.
///
/// @return It, in sixteenths of the game's: WSMOD_SQUARE_GAME_SIXTEENTHS while the off switch is there.
[[nodiscard]] uint32_t wsmod_square_limits_sixteenths();

/// Call on the main thread to learn whether the squares are grown with ours now, at whatever density.
///
/// @return False while the off switch is there, or if the numbers could not be written.
[[nodiscard]] bool wsmod_square_limits_raised();

#endif
