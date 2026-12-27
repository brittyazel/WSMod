// sea_sizes - where the sea lies and what it is made of
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_SEA_SIZES_H
#define WSMOD_DISTANCE_RENDER_SEA_SIZES_H

/// How high the sea lies, in metres: the same on every map (FUN_14037c910 writes it, build 16042).
#define WSMOD_SEA_LEVEL_M (-1000.0f)
/// The game draws it cell by cell. How long a cell's side is, in metres, and which one, counted from the west and from
/// the north, starts at the middle of the world.
#define WSMOD_SEA_CELL_M 32
#define WSMOD_SEA_MIDDLE_CELL 1024
/// How far from the player the sea is drawn, in metres: the game's camera sees up to 3,081 m along the view.
#define WSMOD_SEA_END_M 3070.0f
/// How many cells around the player's square it is known of, in each direction: 15 squares.
#define WSMOD_SEA_CELLS_ACROSS 240

#endif
