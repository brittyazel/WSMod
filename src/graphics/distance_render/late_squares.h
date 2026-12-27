// late_squares - which squares of ground the game has yet to finish
//
// The game (build 16042) draws nothing of a square of 32 m, the things on it included, before all that stands on it is
// loaded, and a thing on several squares comes with the first of them. Whoever travels fast, as by taxi, is within the
// view distance of squares that are not finished. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LATE_SQUARES_H
#define WSMOD_DISTANCE_RENDER_LATE_SQUARES_H

#include "../../platform/game/object_arrival.h"

#include <stddef.h>
#include <stdint.h>

/// How long a square's side is, in metres.
#define WSMOD_GROUND_SQUARE_M 32.0f
/// The column, and the row, that begins in the middle of the world.
#define WSMOD_GROUND_MIDDLE 1024
/// More columns, and rows, than are ever loaded at once: the largest view distance is 920 m.
#define WSMOD_LATE_ACROSS 64

/// The squares that are not finished, each at its column's and row's remainders.
typedef struct {
    size_t count;
    uint64_t rows[WSMOD_LATE_ACROSS];
} WSModLateSquares;

/// Call to begin anew.
///
/// @param late  Receives no squares.
void wsmod_late_squares_clear(WSModLateSquares* late);

/// Call for each square that is not finished.
///
/// @param late    To these.
/// @param column  The square's column.
/// @param row     And its row.
void wsmod_late_squares_add(WSModLateSquares* late, int32_t column, int32_t row);

/// Call to learn whether the game has a thing to draw.
///
/// @param late    The squares that are not finished.
/// @param from    Where the world is seen from.
/// @param view_m  The view distance.
/// @param body    The room the thing takes.
/// @return False if all squares it is on within the view distance are among those.
[[nodiscard]] bool wsmod_late_squares_has(const WSModLateSquares* late, const WSModViewpoint* from, float view_m,
                                          const WSModBody* body);

#endif
