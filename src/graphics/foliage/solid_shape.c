// solid_shape.c - going through the triangles (see solid_shape.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "solid_shape.h"

#include <float.h>
#include <math.h>
#include <string.h>

/// The most nodes that can wait to be looked at: a tree is far less deep.
static constexpr size_t MOST_WAITING = 256;

/// The box around the plants, in a shape's own coordinates.
typedef struct {
    float least[3];
    float most[3];
} ShapeBox;

/// Turns a matrix around.
///
/// @param matrix  Its rows.
/// @param around  Receives the columns of the one that undoes it.
/// @return False if it flattens things, so that nothing undoes it.
static bool turn_around(const float matrix[3][3], float around[3][3]) {
    for (size_t i = 0; i < 3; i++) {
        const float* second = matrix[(i + 1) % 3];
        const float* third = matrix[(i + 2) % 3];
        around[i][0] = second[1] * third[2] - second[2] * third[1];
        around[i][1] = second[2] * third[0] - second[0] * third[2];
        around[i][2] = second[0] * third[1] - second[1] * third[0];
    }
    const float determinant = matrix[0][0] * around[0][0] + matrix[0][1] * around[0][1] + matrix[0][2] * around[0][2];
    if (!(fabsf(determinant) > FLT_MIN)) {
        return false;
    }
    for (size_t i = 0; i < 3; i++) {
        for (size_t axis = 0; axis < 3; axis++) {
            around[i][axis] /= determinant;
        }
    }
    return true;
}

/// Turns the matrix around, and its move with it.
bool wsmod_solid_shape_place(WSModSolidShape* shape, const float matrix[16]) {
    float rows[3][3];
    for (size_t row = 0; row < 3; row++) {
        memcpy(rows[row], matrix + row * 4, sizeof rows[row]);
    }
    float columns[3][3];
    if (!turn_around(rows, columns)) {
        return false;
    }
    const float* move = matrix + 12;
    for (size_t axis = 0; axis < 3; axis++) {
        shape->position[axis] = 0.0f;
        for (size_t row = 0; row < 3; row++) {
            shape->axes[row][axis] = columns[axis][row];
            shape->position[axis] -= move[row] * shape->axes[row][axis];
        }
    }
    return true;
}

/// Works out the box around the plants' box in a shape's coordinates.
///
/// @param shape  The shape.
/// @param sweep  The plants.
/// @param box    Receives it.
/// @return False if the shape is flattened, so that it has none.
static bool box_in_shape(const WSModSolidShape* shape, const WSModWallSweep* sweep, ShapeBox* box) {
    float columns[3][3];
    if (!turn_around(shape->axes, columns)) {
        return false;
    }
    for (size_t i = 0; i < 3; i++) {
        float middle = 0.0f;
        float half = 0.0f;
        for (size_t axis = 0; axis < 3; axis++) {
            const float part = columns[i][axis];
            middle += part * ((sweep->least[axis] + sweep->most[axis]) / 2.0f - shape->position[axis]);
            half += fabsf(part) * (sweep->most[axis] - sweep->least[axis]) / 2.0f;
        }
        box->least[i] = middle - half;
        box->most[i] = middle + half;
    }
    return true;
}

/// Sweeps one triangle if it may be near the plants.
///
/// @param shape    The shape.
/// @param numbers  The triangle's corners.
/// @param box      The box around the plants in the shape's coordinates.
/// @param sweep    The plants.
static void sweep_triangle(const WSModSolidShape* shape, const uint32_t numbers[3], const ShapeBox* box,
                           const WSModWallSweep* sweep) {
    const float* corners[3];
    for (size_t i = 0; i < 3; i++) {
        corners[i] = shape->corners + (size_t)numbers[i] * 3;
    }
    for (size_t axis = 0; axis < 3; axis++) {
        const float first = corners[0][axis];
        const float second = corners[1][axis];
        const float third = corners[2][axis];
        const float least = box->least[axis];
        const float most = box->most[axis];
        const bool all_below = first < least && second < least && third < least;
        const bool all_above = first > most && second > most && third > most;
        if (all_below || all_above) {
            return;
        }
    }
    float points[3][3];
    for (size_t i = 0; i < 3; i++) {
        for (size_t axis = 0; axis < 3; axis++) {
            points[i][axis] = corners[i][0] * shape->axes[0][axis] + corners[i][1] * shape->axes[1][axis] +
                corners[i][2] * shape->axes[2][axis] + shape->position[axis];
        }
    }
    wsmod_wall_sweep_triangle(sweep, points);
}

/// Sweeps a tree. Its splits are not looked at: the box leaves out nearly as much.
///
/// @param shape  The shape.
/// @param box    The box around the plants in the shape's coordinates.
/// @param sweep  The plants.
static void sweep_tree(const WSModSolidShape* shape, const ShapeBox* box, const WSModWallSweep* sweep) {
    uint32_t waiting[MOST_WAITING];
    size_t count = 0;
    waiting[count] = shape->root;
    count++;
    while (count > 0) {
        count--;
        const WSModSolidNode* node = &shape->nodes[waiting[count]];
        for (uint32_t i = 0; i + 3 <= node->index_count; i += 3) {
            sweep_triangle(shape, shape->indices + node->first_index + i, box, sweep);
        }
        for (size_t i = 0; i < 2; i++) {
            if (node->children[i] != 0 && count < MOST_WAITING) {
                waiting[count] = node->children[i];
                count++;
            }
        }
    }
}

/// Goes through the tree, or through the list's solid triangles.
void wsmod_solid_shape_sweep(const WSModSolidShape* shape, const WSModWallSweep* sweep) {
    ShapeBox box;
    if (!box_in_shape(shape, sweep, &box)) {
        return;
    }
    if (shape->nodes != nullptr) {
        sweep_tree(shape, &box, sweep);
        return;
    }
    for (uint32_t i = 0; i < shape->triangle_count; i++) {
        if ((shape->flags[(size_t)i * 2] & WSMOD_SOLID_TRIANGLE) != 0) {
            sweep_triangle(shape, shape->indices + (size_t)i * 3, &box, sweep);
        }
    }
}
