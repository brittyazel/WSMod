// grass_lean - how far the game's long grass lies over, and tipping a tuft of it up
//
// A tuft of grass is one sheet with a picture of blades on it. How far it lies over is in its model, and many lie more
// flat than they stand: Galeras' long grass, which grows around Thayd too, is 64 to 69 degrees from upright. This works
// out how a tuft must be placed to stand at 45 degrees, give or take up to 5, tipped about the edge its blades grow
// from, so that their roots stay on the ground. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_GRASS_LEAN_H
#define WSMOD_FOLIAGE_GRASS_LEAN_H

#include <stdint.h>

/// How a grass model lies, in its own coordinates (y is up).
typedef struct {
    const char* file; ///< The model's file name, in lower case.
    float lean; ///< The blades' angle from upright, in radians.
    float towards_x; ///< The direction they lean in, on the ground: of length 1.
    float towards_z;
    float root; ///< How far in that direction the edge is that they grow from.
    bool follows_ground; ///< The game stands it square to the ground, else upright on any slope.
} WSModGrassLean;

/// A plant as the game places it: these three decide where its points go.
typedef struct {
    float position[3];
    float up[3]; ///< The direction its model's up gets, of length 1: the ground's normal.
    float turn; ///< Its turn about that, in radians.
    float scale;
} WSModPlacedPlant;

/// Call to find out whether a model is a grass that is to be tipped up.
///
/// @param path  The model's path, in UTF-16, ended by a 0.
/// @return How it lies, or nullptr if it is not.
[[nodiscard]] const WSModGrassLean* wsmod_grass_lean_of(const uint16_t* path);

/// Call to tip a placed tuft up. How far within the 5 degrees comes from its place, so it is the same each time.
///
/// @param lean   How its model lies.
/// @param plant  The tuft; its position and up are changed.
void wsmod_grass_lean_raise(const WSModGrassLean* lean, WSModPlacedPlant* plant);

/// Call to work out where a point of a model goes.
///
/// @param plant  The placed plant.
/// @param point  The point, in the model's coordinates.
/// @param world  Receives where it goes.
void wsmod_grass_lean_place(const WSModPlacedPlant* plant, const float point[3], float world[3]);

#endif
