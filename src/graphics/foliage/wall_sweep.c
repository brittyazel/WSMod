// wall_sweep.c - the grid of plants and the test of a triangle (see wall_sweep.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "wall_sweep.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// The size of a square of the grid, in meters, and the most squares along a side: a patch of ground is 32 m wide.
static constexpr float SQUARE_SIZE = 0.5f;
static constexpr size_t MOST_SQUARES = 96;
/// How far a square's corner is from its middle, and a little for rounding.
static constexpr float SQUARE_HALF_DIAGONAL = 0.70710678f * SQUARE_SIZE + 0.001f;

/// The lesser of two numbers. (fminf is a call, which this cannot afford.)
///
/// @param first   One.
/// @param second  The other.
/// @return It.
static inline float lesser(const float first, const float second) {
    return first < second ? first : second;
}

/// The greater of two numbers.
///
/// @param first   One.
/// @param second  The other.
/// @return It.
static inline float greater(const float first, const float second) {
    return first > second ? first : second;
}

/// How long something is, seen from above. (hypotf is slow with MinGW.)
///
/// @param x  Its length along x.
/// @param z  Its length along z.
/// @return It.
static inline float length_above(const float x, const float z) {
    return sqrtf(x * x + z * z);
}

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

/// Some squares of the grid: those from the first to the last, along x and z.
typedef struct {
    size_t x_first;
    size_t x_last;
    size_t z_first;
    size_t z_last;
} SquareRange;

/// Finds the squares that a box covers.
///
/// @param sweep   The grid.
/// @param x_least The box's least x.
/// @param x_most  Its most.
/// @param z_least Its least z.
/// @param z_most  Its most.
/// @return Them.
static SquareRange squares_of(const WSModWallSweep* sweep, const float x_least, const float x_most, const float z_least,
                              const float z_most) {
    const SquareRange range = {
            .x_first = square_at(x_least - sweep->least[0], sweep->wide),
            .x_last = square_at(x_most - sweep->least[0], sweep->wide),
            .z_first = square_at(z_least - sweep->least[2], sweep->deep),
            .z_last = square_at(z_most - sweep->least[2], sweep->deep),
        };
    return range;
}

/// The middle of a square along one side.
///
/// @param corner  Where the grid starts.
/// @param square  The square's number.
/// @return It.
static float middle_of(const float corner, const size_t square) {
    return corner + ((float)square + 0.5f) * SQUARE_SIZE;
}

/// Works out the box around all lines and the size of the grid.
///
/// @param sweep  Receives them.
/// @param count  How many lines there are.
static void measure(WSModWallSweep* sweep, const size_t count) {
    memcpy(sweep->least, sweep->lines[0].root, sizeof sweep->least);
    memcpy(sweep->most, sweep->lines[0].root, sizeof sweep->most);
    for (size_t i = 0; i < count; i++) {
        const WSModPlantLine* line = &sweep->lines[i];
        for (size_t axis = 0; axis < 3; axis++) {
            sweep->least[axis] = lesser(sweep->least[axis], lesser(line->root[axis], line->tip[axis]));
            sweep->most[axis] = greater(sweep->most[axis], greater(line->root[axis], line->tip[axis]));
        }
    }
    sweep->wide = square_at(sweep->most[0] - sweep->least[0], MOST_SQUARES) + 1;
    sweep->deep = square_at(sweep->most[2] - sweep->least[2], MOST_SQUARES) + 1;
    sweep->cut_off = sweep->wide == MOST_SQUARES || sweep->deep == MOST_SQUARES;
}

/// Counts a line in each square it passes over, or notes it there.
///
/// @param sweep   The grid; `first` has for each square, one place further on, its count or where to note the next.
/// @param number  The line's number.
/// @param note    True to note it.
static void pass_over(const WSModWallSweep* sweep, const uint32_t number, const bool note) {
    const WSModPlantLine* line = &sweep->lines[number];
    WSModNotedPlant plant = {.number = number};
    for (size_t axis = 0; axis < 3; axis++) {
        plant.root[axis] = line->root[axis];
        plant.along[axis] = line->tip[axis] - line->root[axis];
    }
    const SquareRange range = squares_of(sweep, lesser(line->root[0], line->tip[0]),
                                         greater(line->root[0], line->tip[0]), lesser(line->root[2], line->tip[2]),
                                         greater(line->root[2], line->tip[2]));
    const float room = length_above(plant.along[0], plant.along[2]) * SQUARE_HALF_DIAGONAL;
    for (size_t z = range.z_first; z <= range.z_last; z++) {
        const float to_z = middle_of(sweep->least[2], z) - plant.root[2];
        for (size_t x = range.x_first; x <= range.x_last; x++) {
            const float to_x = middle_of(sweep->least[0], x) - plant.root[0];
            if (!sweep->cut_off && fabsf(to_x * plant.along[2] - to_z * plant.along[0]) > room) {
                continue;
            }
            uint32_t* place = &sweep->first[z * sweep->wide + x + 1];
            if (note) {
                sweep->noted[*place] = plant;
            }
            (*place)++;
        }
    }
}

/// Counts the plants of each square, then notes them one square after the other.
bool wsmod_wall_sweep_init(WSModWallSweep* sweep, WSModPlantLine* lines, const size_t count) {
    memset(sweep, 0, sizeof *sweep);
    sweep->lines = lines;
    measure(sweep, count);
    const size_t squares = sweep->wide * sweep->deep;
    sweep->first = calloc(squares + 1, sizeof *sweep->first);
    if (sweep->first == nullptr) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        pass_over(sweep, (uint32_t)i, false);
    }
    // from each square's count to where it starts: as its plants are noted, that moves on to where the next one does
    uint32_t total = 0;
    for (size_t square = 1; square <= squares; square++) {
        const uint32_t here = sweep->first[square];
        sweep->first[square] = total;
        total += here;
    }
    sweep->noted = malloc((total > 0 ? total : 1) * sizeof *sweep->noted);
    if (sweep->noted == nullptr) {
        wsmod_wall_sweep_free(sweep);
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        pass_over(sweep, (uint32_t)i, true);
    }
    return true;
}

/// Frees the grid; the lines are the caller's.
void wsmod_wall_sweep_free(WSModWallSweep* sweep) {
    free(sweep->first);
    free(sweep->noted);
    sweep->first = nullptr;
    sweep->noted = nullptr;
}

/// A triangle, ready to be tested.
typedef struct {
    float corner[3]; ///< A corner.
    float to_second[3]; ///< From it to the others.
    float to_third[3];
    float front[3]; ///< Points out of its front; as long as twice its area.
} SweptTriangle;

/// The cross product.
///
/// @param first   One direction.
/// @param second  The other.
/// @param result  Receives it.
static void cross(const float first[3], const float second[3], float result[3]) {
    result[0] = first[1] * second[2] - first[2] * second[1];
    result[1] = first[2] * second[0] - first[0] * second[2];
    result[2] = first[0] * second[1] - first[1] * second[0];
}

/// The dot product.
///
/// @param first   One direction.
/// @param second  The other.
/// @return It.
static float dot(const float first[3], const float second[3]) {
    return first[0] * second[0] + first[1] * second[1] + first[2] * second[2];
}

/// Tells whether a plant's line goes through a triangle and leaves through its front (Moeller and Trumbore's test).
///
/// @param triangle  The triangle.
/// @param plant     The plant.
/// @return True if so.
static bool leaves(const SweptTriangle* triangle, const WSModNotedPlant* plant) {
    const float outward = dot(plant->along, triangle->front);
    if (outward <= 0.0f) {
        return false; // along it, or into its front
    }
    float from[3];
    for (size_t axis = 0; axis < 3; axis++) {
        from[axis] = plant->root[axis] - triangle->corner[axis];
    }
    const float where = -dot(from, triangle->front); // of `outward`: 0 at the root, all of it at the tip
    if (where < 0.0f || where > outward) {
        return false;
    }
    float across[3];
    cross(from, plant->along, across);
    const float share_b = -dot(triangle->to_third, across);
    const float share_c = dot(triangle->to_second, across);
    return share_b >= 0.0f && share_c >= 0.0f && share_b + share_c <= outward;
}

/// Tests the plants of one square of the grid.
///
/// @param sweep     The plants.
/// @param square    The square's number.
/// @param triangle  The triangle.
static void sweep_square(const WSModWallSweep* sweep, const size_t square, const SweptTriangle* triangle) {
    for (uint32_t i = sweep->first[square]; i < sweep->first[square + 1]; i++) {
        const WSModNotedPlant* plant = &sweep->noted[i];
        if (leaves(triangle, plant)) {
            sweep->lines[plant->number].comes_out = true;
        }
    }
}

/// Goes over the squares it covers, and of those only the ones near its plane at the heights where there are plants: a
/// wall crosses few of the squares its box covers.
void wsmod_wall_sweep_triangle(const WSModWallSweep* sweep, const float points[3][3]) {
    float least[3];
    float most[3];
    for (size_t axis = 0; axis < 3; axis++) {
        least[axis] = lesser(points[0][axis], lesser(points[1][axis], points[2][axis]));
        most[axis] = greater(points[0][axis], greater(points[1][axis], points[2][axis]));
        if (most[axis] < sweep->least[axis] || least[axis] > sweep->most[axis]) {
            return;
        }
    }
    SweptTriangle triangle;
    memcpy(triangle.corner, points[0], sizeof triangle.corner);
    for (size_t axis = 0; axis < 3; axis++) {
        triangle.to_second[axis] = points[1][axis] - points[0][axis];
        triangle.to_third[axis] = points[2][axis] - points[0][axis];
    }
    cross(triangle.to_second, triangle.to_third, triangle.front);

    const SquareRange range = squares_of(sweep, least[0], most[0], least[2], most[2]);
    if (range.x_first == range.x_last && range.z_first == range.z_last) {
        sweep_square(sweep, range.z_first * sweep->wide + range.x_first, &triangle);
        return;
    }
    const float low = greater(least[1], sweep->least[1]);
    const float high = lesser(most[1], sweep->most[1]);
    const float to_middle_height = (low + high) / 2.0f - triangle.corner[1];
    const float level = length_above(triangle.front[0], triangle.front[2]);
    const float room = SQUARE_HALF_DIAGONAL * level + fabsf(triangle.front[1]) * ((high - low) / 2.0f + 0.001f);
    for (size_t z = range.z_first; z <= range.z_last; z++) {
        for (size_t x = range.x_first; x <= range.x_last; x++) {
            const float to_middle[3] = {
                    middle_of(sweep->least[0], x) - triangle.corner[0], to_middle_height,
                    middle_of(sweep->least[2], z) - triangle.corner[2],
                };
            if (sweep->cut_off || fabsf(dot(to_middle, triangle.front)) <= room) {
                sweep_square(sweep, z * sweep->wide + x, &triangle);
            }
        }
    }
}
