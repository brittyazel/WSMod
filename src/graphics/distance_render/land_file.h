// land_file - what the ground of a square of land is made of, read from the game's map file
//
// Map\Eastern\Eastern.3848.area has a record for each of the square's 16 x 16 cells of 32 m, which says by a flag for
// each of its parts whether it has it. Used here are the heights, one every 2 m; the numbers of the four textures the
// cell's ground is mixed from; how much of each there is, and a tint, one every half metre. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_FILE_H
#define WSMOD_DISTANCE_RENDER_LAND_FILE_H

#include <stddef.h>
#include <stdint.h>

/// How many cells a square has in each direction, and how many textures a cell.
#define WSMOD_LAND_CELLS 16
#define WSMOD_CELL_LAYERS 4
/// How many heights are kept in each direction, 2 m apart, and how many shares and tints, 1 m apart.
#define WSMOD_LAND_HEIGHTS 256
#define WSMOD_LAND_PIXELS 512

/// A square's ground.
typedef struct {
    uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS]; ///< In 1/16 m from -2048 m on.
    /// For each cell the numbers of its textures in the game's table; all 0: there is no ground.
    uint32_t layers[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS][WSMOD_CELL_LAYERS];
    /// How much there is of the first three textures, 0 to 255; the rest is the fourth.
    uint8_t shares[WSMOD_LAND_PIXELS][WSMOD_LAND_PIXELS][3];
    uint8_t tint[WSMOD_LAND_PIXELS][WSMOD_LAND_PIXELS][3]; ///< The ground is multiplied by it; 128 is 1.
} WSModLandGround;

/// Call to read a square's file.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param out   Receives the ground; cells without a record, or with one that is not known, have none.
/// @return False if it is not a map file.
[[nodiscard]] bool wsmod_land_file_read(const void* file, size_t size, WSModLandGround* out);

#endif
