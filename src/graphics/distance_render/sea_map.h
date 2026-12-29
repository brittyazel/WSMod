// sea_map - where the sea is around the player, and which of it is in the picture
//
// The game draws the sea on cells of 32 m whose ground it has loaded: up to the view distance, and nowhere past the
// edge of a map. Here is what the map files say of the cells behind that. Where a map has nothing, past its edge or in
// a part that was left out, the sea goes on from the cells beside it. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_SEA_MAP_H
#define WSMOD_DISTANCE_RENDER_SEA_MAP_H

#include "land_file.h"
#include "land_sizes.h"
#include "sea_sizes.h"

#include "../../platform/game/land_squares.h"

#include <stddef.h>
#include <stdint.h>

/// How many squares from the player's it is known of, in each direction.
#define WSMOD_SEA_SQUARES 7
#define WSMOD_SEA_ACROSS (2 * WSMOD_SEA_SQUARES + 1)

/// A square's cells, row by row from the north: bit n is the one n places from the west.
typedef struct {
    uint16_t sea[WSMOD_LAND_CELLS];
    uint16_t nothing[WSMOD_LAND_CELLS]; ///< Neither sea nor ground.
    WSModCellWaves waves[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS];
} WSModSeaSquare;

/// Call to find a square's, on any thread.
///
/// @param ground  What its file has.
/// @param out     Receives them.
void wsmod_sea_square(const WSModLandGround* ground, WSModSeaSquare* out);

/// What is known of the sea. Zero-initialized: nothing, and there is none.
typedef struct {
    struct {
        bool there;
        WSModSquare square;
        WSModSeaSquare cells;
    } places[WSMOD_SQUARES]; ///< What the files say, each square in its place (land_squares).
    bool settled; ///< What follows is worked out of that.
    WSModSquare middle; ///< The square in the middle of it.
    bool any[WSMOD_SEA_ACROSS][WSMOD_SEA_ACROSS]; ///< Whether a square around it has some, by row and column.
    uint8_t around[WSMOD_SEA_CELLS_ACROSS][WSMOD_SEA_CELLS_ACROSS]; ///< The cells, by row: 1 where the sea is.
} WSModSeaMap;

/// Call to put a square in, in place of the one that had its place.
///
/// @param map     The map.
/// @param square  The square.
/// @param cells   Its cells.
void wsmod_sea_map_put(WSModSeaMap* map, WSModSquare square, const WSModSeaSquare* cells);

/// Call to take what is in a place away.
///
/// @param map    The map.
/// @param place  The place.
void wsmod_sea_map_clear(WSModSeaMap* map, size_t place);

/// Call before `middle` and `around` are read, with where the player is.
///
/// @param map  The map.
/// @param x    The player, in meters to the east.
/// @param z    And to the south.
/// @return True if they are not what they were at the last call.
bool wsmod_sea_map_settle(WSModSeaMap* map, float x, float z);

/// Call after wsmod_sea_map_settle to learn which kinds of wave the files give a cell.
///
/// @param map     The map.
/// @param column  Its column from the west, as the game counts them.
/// @param row     And its row from the north.
/// @return Its waves; nullptr if its file is not there or gives it none.
[[nodiscard]] const WSModCellWaves* wsmod_sea_waves_at(const WSModSeaMap* map, int32_t column, int32_t row);

/// How much there is of each kind of wave all around, cell by cell as in WSModSeaMap's `around`: of the first three;
/// the rest is the fourth. The last number is 255.
typedef uint8_t WSModSeaShares[WSMOD_SEA_CELLS_ACROSS][WSMOD_SEA_CELLS_ACROSS][4];

/// Call after wsmod_sea_map_settle to work that out, for four kinds that are drawn everywhere. A cell without waves is
/// given those of the nearest that has some.
///
/// @param map    The map.
/// @param kinds  The four. What a cell has of another kind goes to the one that has its place among them, or if that
///               is 0 to the last that is not.
/// @param out    Receives them. Without any waves around all is the fourth.
void wsmod_sea_shares(const WSModSeaMap* map, const uint32_t kinds[WSMOD_CELL_WAVES], WSModSeaShares out);

/// How the sea is seen. Distances are in meters.
typedef struct {
    float middle[3]; ///< What distances are measured from, in the world: the player.
    float to_clip[4][4]; ///< From a place relative to it to the screen (far_camera).
    /// Tells whether a box is hidden behind something (wsmod_scene_view_box_hidden).
    bool (*hidden)(const uint8_t* scene, const float min[3], const float max[3]);
    const uint8_t* scene; ///< For that.
} WSModSeaView;

/// Call after wsmod_sea_map_settle to learn whether any of the sea can be in the picture, near or far.
///
/// @param map   Where the sea is.
/// @param view  How it is seen.
/// @return False if none can.
[[nodiscard]] bool wsmod_sea_shows(const WSModSeaMap* map, const WSModSeaView* view);

#endif
