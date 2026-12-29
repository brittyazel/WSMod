// land_squares - the squares the land is divided into, and where each is kept
//
// The game has a file for every square of 512 m: Map\Eastern\Eastern.3848.area, with the square's row (to the south)
// and column (to the east) in hexadecimal, square 40,40 starting at the middle of the world. Those around the player
// are kept in textures that wrap around (land_ground): a square always has the same place in them, and one that comes
// into reach takes the place of the one that left on the other side. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_LAND_SQUARES_H
#define WSMOD_GAME_LAND_SQUARES_H

#include "map_sizes.h"

#include <stddef.h>
#include <stdint.h>

/// How many squares the textures hold.
#define WSMOD_SQUARES (WSMOD_SQUARES_ACROSS * WSMOD_SQUARES_ACROSS)
/// The longest name of a file, with its end.
#define WSMOD_SQUARE_NAME_MAX 260

/// A square.
typedef struct {
    int32_t column; ///< From the west.
    int32_t row; ///< From the north.
} WSModSquare;

/// Call to learn which square a point is in.
///
/// @param x  The point, in meters to the east.
/// @param z  And to the south.
/// @return The square.
[[nodiscard]] WSModSquare wsmod_square_at(float x, float z);

/// Call to learn which squares are to be in the textures.
///
/// @param x      The camera, in meters to the east.
/// @param z      And to the south.
/// @param first  Receives the one furthest to the north and west; WSMOD_SQUARES_ACROSS columns and rows from it are.
void wsmod_squares_around(float x, float z, WSModSquare* first);

/// Call to learn whether two are the same square.
///
/// @param first   One.
/// @param second  The other.
/// @return True if so.
[[nodiscard]] static inline bool wsmod_square_same(const WSModSquare first, const WSModSquare second) {
    return first.column == second.column && first.row == second.row;
}

/// Call to learn a square's place in the textures.
///
/// @param square  The square.
/// @return Its place: the column, and WSMOD_SQUARES_ACROSS times the row.
[[nodiscard]] size_t wsmod_square_place(WSModSquare square);

/// Call to learn which square belongs in a place.
///
/// @param place  The place, below WSMOD_SQUARES.
/// @param first  What wsmod_squares_around gave.
/// @return The square.
[[nodiscard]] WSModSquare wsmod_square_in_place(size_t place, WSModSquare first);

/// Call to get the name of a square's file.
///
/// @param folder  The map's folder.
/// @param name    The name of the map its far land is from: the map's own with "_Low" after it, which is left out.
/// @param square  The square.
/// @param out     Receives the file's name.
/// @return False if there is no such square or the name is too long.
[[nodiscard]] bool wsmod_square_file_name(const uint16_t* folder, const uint16_t* name, WSModSquare square,
                                          uint16_t out[WSMOD_SQUARE_NAME_MAX]);

#endif
