// wall_sweep - which plants come out of a wall
//
// A plant that took root behind a wall, inside a rock or under a floor comes out through it. Here each plant is a line
// from its root to its tip, and the plants are sorted into a grid by where they stand. Each triangle of a solid thing
// then looks only at the plants beside it, and marks those whose line leaves it through its front. A plant that stands
// in front of a wall and leans into it is not marked: grass grows right up to a wall. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_WALL_SWEEP_H
#define WSMOD_FOLIAGE_WALL_SWEEP_H

#include <stddef.h>
#include <stdint.h>

/// A plant's line (y is up).
typedef struct {
    float root[3];
    float tip[3];
    bool comes_out; ///< Set by wsmod_wall_sweep_triangle.
} WSModPlantLine;

/// The plants, sorted by where they stand.
typedef struct {
    WSModPlantLine* lines; ///< The caller's.
    uint32_t* order; ///< The lines' numbers, square after square of the grid.
    uint32_t* first; ///< Where each square starts in `order`, and one more for the end.
    size_t wide; ///< Squares along x.
    size_t deep; ///< Squares along z.
    float least[3]; ///< The box around all lines.
    float most[3];
    float corner[2]; ///< The least x and z of all roots.
    float reach; ///< The farthest a tip is from its root, seen from above.
} WSModWallSweep;

/// Call to sort some plants. wsmod_wall_sweep_free lets go of it.
///
/// @param sweep  Receives them.
/// @param lines  The plants, which must stay where they are until then.
/// @param count  How many: at least 1.
/// @return False if there is no memory: nothing needs to be freed then.
[[nodiscard]] bool wsmod_wall_sweep_init(WSModWallSweep* sweep, WSModPlantLine* lines, size_t count);

/// Call for each triangle of a solid thing: marks the plants that come out of it.
///
/// @param sweep   The plants.
/// @param points  The triangle's corners in the world. Its front is the side from which they run against the clock
///                (b - a) x (c - a), as in the game's own test.
void wsmod_wall_sweep_triangle(const WSModWallSweep* sweep, const float points[3][3]);

/// Call when all triangles were swept.
///
/// @param sweep  The plants.
void wsmod_wall_sweep_free(WSModWallSweep* sweep);

#endif
