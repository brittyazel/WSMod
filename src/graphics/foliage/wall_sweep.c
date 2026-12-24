// wall_sweep.c - the grid of plants and the test of a triangle (see wall_sweep.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wall_sweep.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// The size of a square of the grid, in metres, and the most squares along a side: a patch of ground is 32 m wide.
static constexpr float SQUARE_SIZE = 1.0f;
static constexpr size_t MOST_SQUARES = 64;
/// How far a square's corner is from its middle.
static constexpr float SQUARE_HALF_DIAGONAL = 0.70710678f * SQUARE_SIZE;

/// Finds the square of the grid for a place along one side.
///
/// @param distance  How far it is from the grid's corner.
/// @param squares   How many squares there are.
/// @return The square's number: the first or last if it is beyond.
static size_t square_at(const float distance, const size_t squares) {
    if (!(distance > 0.0f)) {
        return 0;
    }
    const float number = distance / SQUARE_SIZE;
    return number >= (float)squares ? squares - 1 : (size_t)number;
}

/// Finds the square a plant stands in.
///
/// @param sweep  The grid.
/// @param line   The plant.
/// @return Its number.
static size_t square_of(const WSModWallSweep* sweep, const WSModPlantLine* line) {
    const size_t x = square_at(line->root[0] - sweep->corner[0], sweep->wide);
    const size_t z = square_at(line->root[2] - sweep->corner[1], sweep->deep);
    return z * sweep->wide + x;
}

/// Works out the boxes, the reach and the size of the grid.
///
/// @param sweep  Receives them.
/// @param count  How many lines there are.
static void measure(WSModWallSweep* sweep, const size_t count) {
    float far_corner[2] = {sweep->lines[0].root[0], sweep->lines[0].root[2]};
    memcpy(sweep->corner, far_corner, sizeof far_corner);
    memcpy(sweep->least, sweep->lines[0].root, sizeof sweep->least);
    memcpy(sweep->most, sweep->lines[0].root, sizeof sweep->most);
    for (size_t i = 0; i < count; i++) {
        const WSModPlantLine* line = &sweep->lines[i];
        for (size_t axis = 0; axis < 3; axis++) {
            sweep->least[axis] = fminf(sweep->least[axis], fminf(line->root[axis], line->tip[axis]));
            sweep->most[axis] = fmaxf(sweep->most[axis], fmaxf(line->root[axis], line->tip[axis]));
        }
        sweep->corner[0] = fminf(sweep->corner[0], line->root[0]);
        sweep->corner[1] = fminf(sweep->corner[1], line->root[2]);
        far_corner[0] = fmaxf(far_corner[0], line->root[0]);
        far_corner[1] = fmaxf(far_corner[1], line->root[2]);
        sweep->reach = fmaxf(sweep->reach, hypotf(line->tip[0] - line->root[0], line->tip[2] - line->root[2]));
    }
    sweep->wide = square_at(far_corner[0] - sweep->corner[0], MOST_SQUARES) + 1;
    sweep->deep = square_at(far_corner[1] - sweep->corner[1], MOST_SQUARES) + 1;
}

/// Counts the plants of each square, then puts their numbers in order.
bool wsmod_wall_sweep_init(WSModWallSweep* sweep, WSModPlantLine* lines, const size_t count) {
    memset(sweep, 0, sizeof *sweep);
    sweep->lines = lines;
    measure(sweep, count);
    const size_t squares = sweep->wide * sweep->deep;
    sweep->first = calloc(squares + 2, sizeof *sweep->first);
    sweep->order = malloc(count * sizeof *sweep->order);
    if (sweep->first == nullptr || sweep->order == nullptr) {
        wsmod_wall_sweep_free(sweep);
        return false;
    }
    // counted two places further on, so that the sums become the starts once each place has been moved on by its plants
    for (size_t i = 0; i < count; i++) {
        sweep->first[square_of(sweep, &lines[i]) + 2]++;
    }
    for (size_t square = 2; square < squares + 2; square++) {
        sweep->first[square] += sweep->first[square - 1];
    }
    for (size_t i = 0; i < count; i++) {
        const size_t square = square_of(sweep, &lines[i]);
        sweep->order[sweep->first[square + 1]++] = (uint32_t)i;
    }
    return true;
}

/// Frees the grid; the lines are the caller's.
void wsmod_wall_sweep_free(WSModWallSweep* sweep) {
    free(sweep->first);
    free(sweep->order);
    sweep->first = nullptr;
    sweep->order = nullptr;
}

/// A triangle, ready to be tested.
typedef struct {
    float a[3]; ///< A corner.
    float ab[3]; ///< From it to the others.
    float ac[3];
    float front[3]; ///< Points out of its front; as long as twice its area.
    float low; ///< Its least and most height.
    float high;
} SweptTriangle;

/// The cross product.
///
/// @param a       One direction.
/// @param b       The other.
/// @param result  Receives it.
static void cross(const float a[3], const float b[3], float result[3]) {
    result[0] = a[1] * b[2] - a[2] * b[1];
    result[1] = a[2] * b[0] - a[0] * b[2];
    result[2] = a[0] * b[1] - a[1] * b[0];
}

/// The dot product.
///
/// @param a  One direction.
/// @param b  The other.
/// @return It.
static float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/// Tells whether a plant's line goes through a triangle and leaves through its front (Moeller and Trumbore's test).
///
/// @param triangle  The triangle.
/// @param line      The plant.
/// @return True if so.
static bool leaves(const SweptTriangle* triangle, const WSModPlantLine* line) {
    float along[3];
    float from[3];
    for (size_t axis = 0; axis < 3; axis++) {
        along[axis] = line->tip[axis] - line->root[axis];
        from[axis] = line->root[axis] - triangle->a[axis];
    }
    const float outward = dot(along, triangle->front);
    if (outward <= 0.0f) {
        return false; // along it, or into its front
    }
    const float where = -dot(from, triangle->front); // of `outward`: 0 at the root, all of it at the tip
    if (where < 0.0f || where > outward) {
        return false;
    }
    float across[3];
    cross(from, along, across);
    const float share_b = -dot(triangle->ac, across);
    const float share_c = dot(triangle->ab, across);
    return share_b >= 0.0f && share_c >= 0.0f && share_b + share_c <= outward;
}

/// Tests the plants of one square of the grid.
///
/// @param sweep     The plants.
/// @param square    The square's number.
/// @param triangle  The triangle.
static void sweep_square(const WSModWallSweep* sweep, const size_t square, const SweptTriangle* triangle) {
    for (uint32_t i = sweep->first[square]; i < sweep->first[square + 1]; i++) {
        WSModPlantLine* line = &sweep->lines[sweep->order[i]];
        const bool below = line->root[1] < triangle->low && line->tip[1] < triangle->low;
        const bool above = line->root[1] > triangle->high && line->tip[1] > triangle->high;
        if (!line->comes_out && !below && !above) {
            line->comes_out = leaves(triangle, line);
        }
    }
}

/// Goes over the squares within a plant's reach of the triangle, and of those only the ones near its plane at the
/// heights where there are plants: a wall crosses few of the squares its box covers.
void wsmod_wall_sweep_triangle(const WSModWallSweep* sweep, const float points[3][3]) {
    float least[3];
    float most[3];
    for (size_t axis = 0; axis < 3; axis++) {
        least[axis] = fminf(points[0][axis], fminf(points[1][axis], points[2][axis]));
        most[axis] = fmaxf(points[0][axis], fmaxf(points[1][axis], points[2][axis]));
        if (most[axis] < sweep->least[axis] || least[axis] > sweep->most[axis]) {
            return;
        }
    }
    SweptTriangle triangle = {.low = least[1], .high = most[1]};
    memcpy(triangle.a, points[0], sizeof triangle.a);
    for (size_t axis = 0; axis < 3; axis++) {
        triangle.ab[axis] = points[1][axis] - points[0][axis];
        triangle.ac[axis] = points[2][axis] - points[0][axis];
    }
    cross(triangle.ab, triangle.ac, triangle.front);

    const float low = fmaxf(least[1], sweep->least[1]);
    const float high = fminf(most[1], sweep->most[1]);
    const float middle_height = (low + high) / 2.0f;
    const float level = hypotf(triangle.front[0], triangle.front[2]);
    const float room = (sweep->reach + SQUARE_HALF_DIAGONAL) * level +
        fabsf(triangle.front[1]) * (high - low) / 2.0f;
    const size_t x_first = square_at(least[0] - sweep->reach - sweep->corner[0], sweep->wide);
    const size_t x_last = square_at(most[0] + sweep->reach - sweep->corner[0], sweep->wide);
    const size_t z_first = square_at(least[2] - sweep->reach - sweep->corner[1], sweep->deep);
    const size_t z_last = square_at(most[2] + sweep->reach - sweep->corner[1], sweep->deep);
    for (size_t z = z_first; z <= z_last; z++) {
        for (size_t x = x_first; x <= x_last; x++) {
            const float middle[3] = {
                    sweep->corner[0] + ((float)x + 0.5f) * SQUARE_SIZE - triangle.a[0], middle_height - triangle.a[1],
                    sweep->corner[1] + ((float)z + 0.5f) * SQUARE_SIZE - triangle.a[2],
                };
            if (fabsf(dot(middle, triangle.front)) <= room * 1.001f) {
                sweep_square(sweep, z * sweep->wide + x, &triangle);
            }
        }
    }
}
