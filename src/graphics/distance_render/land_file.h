// land_file - what the ground of a square of land is made of, read from the game's map file
//
// Map\Eastern\Eastern.3848.area has a record for each of the square's 16 x 16 cells of 32 m, which says by a flag for
// each of its parts whether it has it. Used here are the heights, one every 2 m; the numbers of the four textures the
// cell's ground is mixed from; how much of each there is, and a tint, one every half meter; and whether the sea is over
// it, and with what waves. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_FILE_H
#define WSMOD_DISTANCE_RENDER_LAND_FILE_H

#include "land_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// How many textures a cell has.
#define WSMOD_CELL_LAYERS 4

/// How many kinds of wave a cell of the sea has at most.
#define WSMOD_CELL_WAVES 4

/// The waves of a cell of the sea.
typedef struct {
    uint32_t kinds[WSMOD_CELL_WAVES]; ///< Their numbers in the game's table WorldWaterLayer; all 0: it has none.
    uint8_t shares[WSMOD_CELL_WAVES]; ///< How much of each there is, all over the cell; together about 255.
} WSModCellWaves;

/// How high the ground is where the files say nothing of it, as a square's heights count: 1/8 m below -1024. The rims
/// of all the cells beside such ones have this height there.
constexpr uint16_t WSMOD_LAND_FLAT = 8191 << 1;

/// A square's ground.
typedef struct {
    uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS]; ///< In 1/16 m from -2048 m on.
    /// For each cell the numbers of its textures in the game's table; all 0: there is no ground.
    uint32_t layers[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS][WSMOD_CELL_LAYERS];
    /// How much there is of the first three textures, 0 to 255; the rest is the fourth.
    uint8_t shares[WSMOD_LAND_PIXELS][WSMOD_LAND_PIXELS][3];
    uint8_t tint[WSMOD_LAND_PIXELS][WSMOD_LAND_PIXELS][3]; ///< The ground is multiplied by it; 128 is 1.
    /// For each cell whether the game draws the sea there, at WSMOD_SEA_LEVEL_M: also where all the ground is higher.
    bool sea[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS];
    WSModCellWaves waves[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS]; ///< Of the cells that have it.
} WSModLandGround;

/// Call to read a square's file.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param out   Receives the ground; cells without a record, or with one that is not known, have none.
/// @return False if it is not a map file.
[[nodiscard]] bool wsmod_land_file_read(const void* file, size_t size, WSModLandGround* out);

#endif
