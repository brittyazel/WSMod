// solid_shape - the solid triangles of a prop, one by one
//
// The game keeps a prop's solid parts apart from what it draws, as lists of corners and of triangles. A model's are
// sorted into trees, each for a part of it; those of a building's sections are plain lists in which each triangle has
// flags. This goes through either, leaves out what is nowhere near a box, and hands on the rest. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SOLID_SHAPE_H
#define WSMOD_GAME_SOLID_SHAPE_H

#include <stddef.h>
#include <stdint.h>

/// A node of a model's tree, as in the game's files (build 16042).
typedef struct {
    float split;
    uint32_t first_index; ///< Its triangles: where they start in the list of corner numbers, and how many numbers.
    uint32_t index_count;
    uint32_t children[2]; ///< The nodes below it: 0 for none.
} WSModSolidNode;

/// A flag of a building's triangle: it is solid.
constexpr uint8_t WSMOD_SOLID_TRIANGLE = 2;

/// Something solid. All pointers are the game's.
typedef struct {
    const float* corners; ///< x, y, and z each.
    const uint32_t* indices; ///< Three numbers of corners for each triangle.
    float axes[3][3]; ///< Where its x, y, and z go in the world.
    float position[3];
    const WSModSolidNode* nodes; ///< A model's trees, or nullptr for a plain list.
    uint32_t root; ///< With `nodes`: the tree's first.
    const uint8_t* flags; ///< Without `nodes`: two bytes for each triangle, the first its flags.
    uint32_t triangle_count; ///< Without `nodes`: how many there are.
} WSModSolidShape;

/// Call to place a shape by the matrix that leads from the world into it.
///
/// @param shape   Receives `axes` and `position`.
/// @param matrix  The matrix: four rows of four, for a point written as a row, the last its move.
/// @return False if it cannot be turned around.
[[nodiscard]] bool wsmod_solid_shape_place(WSModSolidShape* shape, const float matrix[16]);

/// Takes a triangle.
///
/// @param context  What was passed with it.
/// @param points   The triangle's corners in the world. Its front is the side from which they run against the clock.
/// @return False to be given no more.
typedef bool WSModSolidTriangle(void* context, const float points[3][3]);

/// Call to go through the triangles of a shape that may be in a box. Some that are not are among them.
///
/// @param shape     The shape.
/// @param least     The box's smallest corner, in the world.
/// @param most      Its largest.
/// @param triangle  What to call for each.
/// @param context   Passed to it.
/// @return False if it wanted no more; true if it was given all of them, in the same order each time.
bool wsmod_solid_shape_triangles(const WSModSolidShape* shape, const float least[3], const float most[3],
                                 WSModSolidTriangle* triangle, void* context);

#endif
