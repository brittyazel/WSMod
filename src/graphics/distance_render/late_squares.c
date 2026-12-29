// late_squares.c - see late_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "late_squares.h"

#include <math.h>
#include <string.h>

/// All of them.
void wsmod_late_squares_clear(WSModLateSquares* late) {
    memset(late, 0, sizeof *late);
}

/// The remainder of a column or a row.
///
/// @param number  It.
/// @return From 0 on, below WSMOD_LATE_ACROSS.
static uint32_t remainder_of(const int32_t number) {
    static_assert((WSMOD_LATE_ACROSS & (WSMOD_LATE_ACROSS - 1)) == 0, "else its bits are no remainder");
    return (uint32_t)number & (WSMOD_LATE_ACROSS - 1);
}

/// Sets its bit.
void wsmod_late_squares_add(WSModLateSquares* late, const int32_t column, const int32_t row) {
    late->rows[remainder_of(row)] |= (uint64_t)1 << remainder_of(column);
    late->count++;
}

/// The column, or row, a place is in.
///
/// @param meters  The place, along x or z.
/// @return It.
static int32_t square_of(const float meters) {
    return (int32_t)floorf(meters / WSMOD_GROUND_SQUARE_M) + WSMOD_GROUND_MIDDLE;
}

/// How far a column, or row, is from a place.
///
/// @param number  It.
/// @param meters  The place, along x or z.
/// @return The distance to its nearer edge, 0 in it.
static float apart(const int32_t number, const float meters) {
    const float first = (float)(number - WSMOD_GROUND_MIDDLE) * WSMOD_GROUND_SQUARE_M;
    const float before = first - meters;
    const float behind = meters - (first + WSMOD_GROUND_SQUARE_M);
    if (before > 0.0f) {
        return before;
    }
    if (behind > 0.0f) {
        return behind;
    }
    return 0.0f;
}

/// Mostly none is late. Else it goes through the thing's squares within the view distance, for one that is finished.
bool wsmod_late_squares_has(const WSModLateSquares* late, const WSModViewpoint* from, const float view_m,
                            const WSModBody* body) {
    if (late->count == 0) {
        return true;
    }
    const int32_t west = square_of(fmaxf(body->min[0], from->middle[0] - view_m));
    const int32_t east = square_of(fminf(body->max[0], from->middle[0] + view_m));
    const int32_t north = square_of(fmaxf(body->min[2], from->middle[2] - view_m));
    const int32_t south = square_of(fminf(body->max[2], from->middle[2] + view_m));
    for (int32_t row = north; row <= south; row++) {
        const float z = apart(row, from->middle[2]);
        for (int32_t column = west; column <= east; column++) {
            const float x = apart(column, from->middle[0]);
            const bool is_late = late->rows[remainder_of(row)] >> remainder_of(column) & 1;
            if (!is_late && x * x + z * z <= view_m * view_m) {
                return true;
            }
        }
    }
    return false;
}
