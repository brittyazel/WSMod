// land_sizes - how the land is divided up
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_SIZES_H
#define WSMOD_DISTANCE_RENDER_LAND_SIZES_H

#include "../../platform/game/map_sizes.h"

/// How many cells a square has in each direction.
#define WSMOD_LAND_CELLS 16
/// How many heights are kept of one in each direction, 2 m apart.
#define WSMOD_LAND_HEIGHTS 256
/// A height is a number of so many to the metre, counted from this far below 0.
#define WSMOD_HEIGHTS_A_METRE 16.0f
#define WSMOD_LAND_LOWEST_M 2048
/// And how many shares and tints, 1 m apart.
#define WSMOD_LAND_PIXELS 512
/// The most patches there are, and how many steps one has in each direction.
#define WSMOD_MOST_PATCHES 2048
#define WSMOD_PATCH_STEPS 16

#endif
