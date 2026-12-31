// ground_shape - the shape of a square of ground itself, without what stands on it
//
// Each square of 32 m has a height every 2 m, and a mark where the ground has a hole, as at a cave's mouth. The game
// reads them the same way to find the ground under something (FUN_1402da040, build 16042), on any thread.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_GROUND_SHAPE_H
#define WSMOD_GAME_GROUND_SHAPE_H

#include <stddef.h>
#include <stdint.h>

/// How many patches a square has each way, and how wide one is, in meters.
constexpr size_t WSMOD_GROUND_PATCHES = 16;
constexpr float WSMOD_GROUND_PATCH_M = 2.0f;
/// How many heights: one more than patches.
constexpr size_t WSMOD_GROUND_CORNERS = WSMOD_GROUND_PATCHES + 1;

/// A square's shape. Rows go along x, from the north.
typedef struct {
    float x; ///< Its corner to the north and west, in the world.
    float z;
    float heights[WSMOD_GROUND_CORNERS][WSMOD_GROUND_CORNERS];
    bool holes[WSMOD_GROUND_PATCHES][WSMOD_GROUND_PATCHES];
} WSModGroundShape;

/// Call from a feature's apply: checks the game's code.
///
/// @return False if it is not the build this knows (logged): wsmod_ground_shape_read then never works.
[[nodiscard]] bool wsmod_ground_shape_start();

/// Call on the main thread to read a square's shape.
///
/// @param square  The square.
/// @param shape   Receives it.
/// @return False if it is not loaded, or not of a kind this knows.
[[nodiscard]] bool wsmod_ground_shape_read(const uint8_t* square, WSModGroundShape* shape);

/// Takes a triangle, as WSModSolidTriangle (game/solid_shape).
///
/// @param context  What was passed with it.
/// @param points   The triangle's corners, in the world.
typedef void WSModGroundTriangle(void* context, const float points[3][3]);

/// Call to go through the triangles of a square's ground, four for each patch around a middle of its own, as the game
/// has them. Holes have none.
///
/// @param shape     The square's shape.
/// @param triangle  What to call for each.
/// @param context   Passed to it.
void wsmod_ground_shape_triangles(const WSModGroundShape* shape, WSModGroundTriangle* triangle, void* context);

#endif
