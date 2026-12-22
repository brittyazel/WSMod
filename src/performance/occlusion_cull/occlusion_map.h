// occlusion_map - what the camera can see, from an earlier frame's depth: built and asked here. Pure C
// (host-testable).
//
// The GPU shrinks the scene's depth buffer to a grid of cells, each holding the nearest and farthest depth in it, and
// the CPU reads that back a few frames later. This turns such a grid into a map for the camera of the frame now:
// - each cell's farthest depth (in metres in front of the camera that drew it) is put back into the world with that
//   camera, and projected with today's camera into a cell of the map; a cell keeps the farthest point that lands in
//   it. A cell nothing lands in (uncovered since, the sky, the edges) hides nothing.
// - each cell then takes the farthest of its 3x3 neighbours, so a hole or an edge never hides what is next to it;
// - levels of the map, each half the size of the one before, take the farthest of 2x2 cells, so a box of any size
//   is checked against at most 2x2 cells.
// A box is hidden when the nearest of its corners is farther than everything in front of it in the map. Every doubt
// (a corner behind the camera, a box off the screen, no map) counts as seen.
//
// Matrices are the game's (Direct3D's) way round: a point is a row [x y z 1] multiplied by the matrix, and the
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
    float m[4][4];
} WSModOcclusionMatrix;

/// How a camera's depth-buffer values turn into metres in front of it: metres = b / (depth - a). True of every
/// perspective projection, whichever way round its depth goes.
typedef struct {
    double a;
    double b;
    float far_metres; ///< The farthest the buffer holds (the far plane): a depth there is the sky, not something.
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

/// Where one cell of the grid landed on the map: the map's cell, and the distance there.
typedef struct {
    uint32_t cell; ///< The map's cell (row * width + column), or UINT32_MAX if it landed nowhere.
    float metres;
} WSModOcclusionLanded;

/// A map for one camera: the levels, the farthest distance (metres) that hides things in each cell.
typedef struct {
    uint32_t width[WSMOD_OCCLUSION_MAX_LEVELS];
    uint32_t height[WSMOD_OCCLUSION_MAX_LEVELS];
    float picture_width; ///< The screen's size in cells of the first level (the grid's picture_width and _height).
    float picture_height;
    uint32_t levels; ///< 0: no map; every box counts as seen.
    float* level[WSMOD_OCCLUSION_MAX_LEVELS]; ///< Into `storage`.
    WSModOcclusionMatrix view_projection; ///< The camera boxes are checked for.
    uint32_t cells_hit; ///< Cells of the first level that a point of the grid landed in (before the 3x3 step).
    // set by wsmod_occlusion_map_begin for wsmod_occlusion_map_land_rows: the grid, and how its cells move
    const WSModOcclusionGrid* grid;
    double inverse[16]; ///< The grid's camera, inverted.
    double to_clip[4][4]; ///< The grid's screen to this camera's clip space.
    bool farther_is_larger; ///< The depth buffer's values grow with distance.
    float lowest_depth; ///< The values that hold something lie strictly between these...
    float highest_depth;
    float camera_depth; ///< ...and never at this one (the camera itself).
    /// Where each cell of the grid landed, one entry per grid cell: each band of rows writes only its own.
    WSModOcclusionLanded landed[WSMOD_OCCLUSION_MAX_WIDTH * WSMOD_OCCLUSION_MAX_HEIGHT];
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

/// Call to multiply two matrices: a point taken through `first`, then `second`.
///
/// @param first   The first.
/// @param second  The second.
/// @param out     Receives first * second (may not be either of them).
void wsmod_occlusion_multiply(const WSModOcclusionMatrix* first, const WSModOcclusionMatrix* second,
                              WSModOcclusionMatrix* out);

/// Call to turn a matrix's rows into its columns.
///
/// @param matrix  The matrix.
/// @param out     Receives it transposed (may not be `matrix`).
void wsmod_occlusion_transpose(const WSModOcclusionMatrix* matrix, WSModOcclusionMatrix* out);

/// Call to invert a matrix.
///
/// @param matrix  The matrix.
/// @param out     Receives its inverse.
/// @return False if it has none (or nearly none); `out` is then unchanged.
[[nodiscard]] bool wsmod_occlusion_invert(const WSModOcclusionMatrix* matrix, WSModOcclusionMatrix* out);

/// Call to check a camera matrix against the six planes the game culls with (its frustum: each plane's normal and
/// distance, the inside on the side where normal . point + distance <= 0, as the game's FUN_14035bdf0 tests). Each of
/// the game's planes counts once if one of the matrix's own (left, right, top, bottom, near, far) is the same plane,
/// facing either way.
///
/// @param view_projection  The matrix.
/// @param planes           The game's six planes, four floats each.
/// @return How many of the game's planes the matrix has (0 to 6).
[[nodiscard]] uint32_t wsmod_occlusion_planes_matched(const WSModOcclusionMatrix* view_projection,
                                                      const float planes[6][4]);

/// Call to find a perspective camera's depth scale.
///
/// @param view_projection  The camera.
/// @param out              Receives the scale.
/// @return False if the matrix is not a perspective projection whose depth goes as b / (depth - a).
[[nodiscard]] bool wsmod_occlusion_depth_scale(const WSModOcclusionMatrix* view_projection,
                                               WSModOcclusionDepthScale* out);

/// Call to turn a depth-buffer value into metres in front of the camera.
///
/// @param scale  The camera's depth scale.
/// @param depth  The value.
/// @return The metres, or a negative number if the value is the sky (the far plane), behind the camera or not a
///         number.
[[nodiscard]] float wsmod_occlusion_metres(const WSModOcclusionDepthScale* scale, float depth);

/// Call once a frame, before any box is tested, to build the map for the camera `view_projection` from a grid read
/// back from an earlier frame, on one thread: begin, every row landed, then finished.
///
/// @param map              The map, overwritten.
/// @param grid             The grid and the camera that drew it (at most WSMOD_OCCLUSION_MAX_WIDTH by _HEIGHT cells).
/// @param view_projection  The camera now.
/// @return False if the grid's or its picture's size is out of range: the map is then empty, and every box
///         counts as seen.
bool wsmod_occlusion_map_build(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                               const WSModOcclusionMatrix* view_projection);

/// Call to start building the map in steps, so that the rows can be landed on several threads: works out how the
/// grid's cells move to `view_projection`. Then call wsmod_occlusion_map_land_rows for every row (each row once, in any
/// order, on any threads), then wsmod_occlusion_map_finish. The map counts as empty until it is finished.
///
/// @param map              The map, overwritten.
/// @param grid             The grid; it must not change until the map is finished.
/// @param view_projection  The camera now.
/// @return False if the grid's or its picture's size is out of range or its camera cannot be inverted: then do not
///         go on (the map is empty, and every box counts as seen).
[[nodiscard]] bool wsmod_occlusion_map_begin(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                                             const WSModOcclusionMatrix* view_projection);

/// Call after wsmod_occlusion_map_begin for the grid's rows from `first` up to `end`: works out where each of their
/// cells lands. Writes only those rows' entries of map->landed, so bands of rows can be done on several threads at
/// once.
///
/// @param map    The map, begun.
/// @param first  The first row.
/// @param end    The row after the last (at most the grid's height).
void wsmod_occlusion_map_land_rows(WSModOcclusionMap* map, uint32_t first, uint32_t end);

/// Call once every row is landed, on one thread: puts the landed cells on the map, spreads each cell's farthest over
/// its neighbours and makes the smaller levels. The map is then ready for boxes.
///
/// @param map  The map.
void wsmod_occlusion_map_finish(WSModOcclusionMap* map);

/// Call to empty a map: every box counts as seen.
///
/// @param map  The map.
void wsmod_occlusion_map_clear(WSModOcclusionMap* map);

/// What wsmod_occlusion_map_explain worked out about a box, for a diagnostic.
typedef struct {
    WSModOcclusionResult result;
    float nearest; ///< Its nearest corner's distance in front of the camera (metres).
    float farthest_in_front; ///< The farthest distance in the cells it covers (metres; INFINITY: something open).
    float screen[4]; ///< Its extent on the screen: left, right, bottom, top (-1..1).
    uint32_t level; ///< The level its cells were read from.
    uint32_t cells[4]; ///< Those cells: first column, last column, first row, last row (on that level).
} WSModOcclusionExplained;

/// Call, as wsmod_occlusion_map_test, to have the reasons too.
///
/// @param map  The map.
/// @param min  The box's smallest corner.
/// @param max  Its largest corner.
/// @param out  Receives what was worked out (the fields past `result` only as far as the test got).
void wsmod_occlusion_map_explain(const WSModOcclusionMap* map, const float min[3], const float max[3],
                                 WSModOcclusionExplained* out);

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
