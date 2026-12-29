// occlusion_map - what the camera can see, from an earlier frame's depth: built and asked here. Pure C
// (host-testable).
//
// The GPU shrinks the scene's depth buffer to a grid of cells, each holding the nearest and farthest depth in it, and
// the CPU reads that back a few frames later. This turns such a grid into a map for the camera of the frame now:
// - each cell's farthest depth (in meters in front of the camera that drew it) is put back into the world with that
//   camera, and projected with today's camera into a cell of the map; a cell keeps the farthest point that lands in
//   it. A cell nothing lands in (uncovered since, the sky, the edges) hides nothing.
// - each cell then takes the farthest of its 3x3 neighbors, so a hole or an edge never hides what is next to it;
// - levels of the map, each half the size of the one before, take the farthest of 2x2 cells, so a box of any size
//   is checked against at most 2x2 cells.
// A box is hidden when the nearest of its corners is farther than everything in front of it in the map. Every doubt
// (a corner behind the camera, a box off the screen, no map) counts as seen.
//
// Matrices are the game's (Direct3D's) way around: a point is a row [x y z 1] multiplied by the matrix, and the
// result's w is the distance in front of the camera.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_MAP_H
#define WSMOD_OCCLUSION_MAP_H

#include <stddef.h>
#include <stdint.h>

/// The widest grid the GPU makes, and the map: the cell size is chosen so that the grid fits.
#define WSMOD_OCCLUSION_MAX_WIDTH 192
/// The tallest grid.
#define WSMOD_OCCLUSION_MAX_HEIGHT 112
/// The most levels a map has (the first is the grid's size; each one after is half as large, down to 1 cell).
#define WSMOD_OCCLUSION_MAX_LEVELS 10

/// A 4x4 matrix, row by row; a point is a row vector multiplied from the left.
typedef struct {
    float rows[4][4];
} WSModOcclusionMatrix;

/// How a camera's depth-buffer values turn into meters in front of it: meters = per_meter /
/// (depth - at_infinity). True of every perspective projection, whichever way around its depth goes.
typedef struct {
    double at_infinity; ///< The depth of what is infinitely far away.
    double per_meter; ///< What is above it, times how many meters away that is.
    float far_meters; ///< The farthest the buffer holds (the far plane): a depth there is the sky, not something.
} WSModOcclusionDepthScale;

/// What the CPU read back, and the camera it was drawn with.
typedef struct {
    /// width * height pairs, row by row from the top: the nearest and farthest depth in the cell, as the depth buffer
    /// holds them.
    const float* cells;
    uint32_t width;
    uint32_t height;
    /// How many cells the picture itself is across and down: less than `width` and `height` when its size is not a
    /// whole number of cells, as the last column or row then reaches past its edge (3440 pixels are 191.1 cells of 18).
    float picture_width;
    float picture_height;
    WSModOcclusionMatrix view_projection; ///< The camera that drew the depth.
    WSModOcclusionDepthScale scale; ///< Its depth scale.
} WSModOcclusionGrid;

/// A map for one camera: the levels, the farthest distance (meters) that hides things in each cell.
typedef struct {
    uint32_t width[WSMOD_OCCLUSION_MAX_LEVELS];
    uint32_t height[WSMOD_OCCLUSION_MAX_LEVELS];
    float picture_width; ///< The screen's size in cells of the first level (the grid's picture_width and _height).
    float picture_height;
    uint32_t levels; ///< 0: no map; every box counts as seen.
    float* level[WSMOD_OCCLUSION_MAX_LEVELS]; ///< Into `storage`.
    WSModOcclusionMatrix view_projection; ///< The camera boxes are checked for.
    uint32_t cells_hit; ///< Cells of the first level that a point of the grid landed in (before the 3x3 step).
    /// The levels, then room for the points as they land (before the 3x3 step): the first level, at most a third more
    /// for the others, and the first level again.
    float storage[WSMOD_OCCLUSION_MAX_WIDTH * WSMOD_OCCLUSION_MAX_HEIGHT * 3];
} WSModOcclusionMap;

/// What wsmod_occlusion_map_test found about a box.
typedef enum {
    WSMOD_OCCLUSION_SEEN, ///< Something in front of it leaves part of it open, or the map does not cover it.
    WSMOD_OCCLUSION_HIDDEN, ///< Everything in front of it is nearer than its nearest corner.
    WSMOD_OCCLUSION_NEAR, ///< A corner is at or behind the camera: counted as seen.
    WSMOD_OCCLUSION_OFF_SCREEN, ///< It is not on the screen at all (the game's own test keeps such boxes now and then).
} WSModOcclusionResult;

/// Call to find a perspective camera's depth scale.
///
/// @param view_projection  The camera.
/// @param out              Receives the scale.
/// @return False if the matrix is not a perspective projection whose depth goes as b / (depth - a).
[[nodiscard]] bool wsmod_occlusion_depth_scale(const WSModOcclusionMatrix* view_projection,
                                               WSModOcclusionDepthScale* out);

/// Call once a frame, before any box is tested, to build the map for the camera `view_projection` from a grid read
/// back from an earlier frame.
///
/// @param map              The map, overwritten.
/// @param grid             The grid and the camera that drew it: 4 to WSMOD_OCCLUSION_MAX_WIDTH cells wide, at most
///                         _HEIGHT high.
/// @param view_projection  The camera now.
/// @return False if the grid's or its picture's size is out of range or its camera cannot be inverted: the map is
///         then empty, and every box counts as seen.
[[nodiscard]] bool wsmod_occlusion_map_build(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                                             const WSModOcclusionMatrix* view_projection);

/// Call to empty a map: every box counts as seen.
///
/// @param map  The map.
void wsmod_occlusion_map_clear(WSModOcclusionMap* map);

/// Call to find out whether a box is hidden. Reads the map only, so any number of threads may call it at once while
/// the map does not change.
///
/// @param map  The map.
/// @param min  The box's smallest corner (x, y, z, in the world).
/// @param max  Its largest corner.
/// @return What was found.
[[nodiscard]] WSModOcclusionResult wsmod_occlusion_map_test(const WSModOcclusionMap* map, const float min[3],
                                                            const float max[3]);

#endif
