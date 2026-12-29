// plant_outline - the few lines that stand for a plant's shape
//
// Whether a plant comes out of a wall is found by the lines from where it grows to where it ends. A tuft of grass is a
// sheet more than a meter wide, so one line down its middle misses blades at its sides: this picks up to three points
// of the model that are far from each other, and for each the point at the bottom that is nearest. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_PLANT_OUTLINE_H
#define WSMOD_FOLIAGE_PLANT_OUTLINE_H

#include <stddef.h>
#include <stdint.h>

/// The most lines a plant gets.
constexpr size_t WSMOD_PLANT_LINES = 3;

/// A plant's lines, in its model's coordinates (y is up).
typedef struct {
    size_t count;
    float roots[WSMOD_PLANT_LINES][3];
    float tips[WSMOD_PLANT_LINES][3];
} WSModPlantOutline;

/// Call to get the lines of a model.
///
/// @param points  Its points; each starts with x, y, and z as floats.
/// @param stride  How far apart they are, in bytes.
/// @param count   How many.
/// @return The lines: none if the model has no height.
[[nodiscard]] WSModPlantOutline wsmod_plant_outline(const uint8_t* points, size_t stride, size_t count);

#endif
