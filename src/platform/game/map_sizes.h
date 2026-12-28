// map_sizes - how the game's maps are divided up
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MAP_SIZES_H
#define WSMOD_GAME_MAP_SIZES_H

/// How long a square's side is, in metres, and which square, counted from the west and from the north, starts at the
/// middle of the world.
#define WSMOD_SQUARE_M 512
#define WSMOD_MIDDLE_SQUARE 64
/// The game loads and draws a square as 16 by 16 squares of ground. The same of those.
#define WSMOD_GROUND_SQUARE_M 32
#define WSMOD_GROUND_MIDDLE 1024
/// How many squares around the player are read in each direction: what is far is drawn up to WSMOD_LAND_END_M away,
/// four squares.
#define WSMOD_SQUARES_ACROSS 10
/// How far from the player the game draws land at all, in metres.
#define WSMOD_LAND_END_M 2048.0f

#endif
