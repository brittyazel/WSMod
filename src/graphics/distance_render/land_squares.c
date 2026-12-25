// land_squares.c - see land_squares.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_squares.h"

#include <math.h>
#include <string.h>

/// The square that starts at the middle of the world, and how many there are at most in each direction.
static constexpr int32_t MIDDLE = 64;
static constexpr int32_t MOST = 128;

/// Counted from the middle of the world.
WSModSquare wsmod_square_at(const float x, const float z) {
    const WSModSquare square = {
            .column = MIDDLE + (int32_t)floorf(x / WSMOD_SQUARE_M), .row = MIDDLE + (int32_t)floorf(z / WSMOD_SQUARE_M),
        };
    return square;
}

/// The first whose far side is within reach, so that the squares lie evenly around the camera.
void wsmod_squares_around(const float x, const float z, WSModSquare* first) {
    constexpr float half = WSMOD_SQUARES_ACROSS / 2.0f;
    first->column = MIDDLE + (int32_t)floorf(x / WSMOD_SQUARE_M - half + 0.5f);
    first->row = MIDDLE + (int32_t)floorf(z / WSMOD_SQUARE_M - half + 0.5f);
}

/// The rest of a division that is never below 0.
///
/// @param n  The number.
/// @return Its rest by WSMOD_SQUARES_ACROSS.
static int32_t wrapped(const int32_t n) {
    const int32_t rest = n % WSMOD_SQUARES_ACROSS;
    return rest < 0 ? rest + WSMOD_SQUARES_ACROSS : rest;
}

/// By the rests of its column and row.
size_t wsmod_square_place(const WSModSquare square) {
    return (size_t)wrapped(square.row) * WSMOD_SQUARES_ACROSS + (size_t)wrapped(square.column);
}

/// The one of those around that has the place's rests.
WSModSquare wsmod_square_in_place(const size_t place, const WSModSquare first) {
    const int32_t column = (int32_t)(place % WSMOD_SQUARES_ACROSS);
    const int32_t row = (int32_t)(place / WSMOD_SQUARES_ACROSS);
    const WSModSquare square = {
            .column = first.column + wrapped(column - first.column), .row = first.row + wrapped(row - first.row),
        };
    return square;
}

/// Adds text to a name.
///
/// @param out     The name.
/// @param length  Its length; changed.
/// @param text    The text.
/// @param count   How much of it.
/// @return False if there is no room for it and an end.
static bool append(uint16_t out[WSMOD_SQUARE_NAME_MAX], size_t* length, const uint16_t* text, const size_t count) {
    if (count >= WSMOD_SQUARE_NAME_MAX - *length) {
        return false;
    }
    memcpy(out + *length, text, count * sizeof *text);
    *length += count;
    out[*length] = 0;
    return true;
}

/// How long a text is, up to the longest name.
///
/// @param text  The text.
/// @return Its length, or WSMOD_SQUARE_NAME_MAX if it is longer.
static size_t length_of(const uint16_t* text) {
    size_t length = 0;
    while (length < WSMOD_SQUARE_NAME_MAX && text[length] != 0) {
        length++;
    }
    return length;
}

/// folder\name.rrcc.area, as FUN_1402dcbe0 makes them.
bool wsmod_square_file_name(const uint16_t* folder, const uint16_t* name, const WSModSquare square,
                            uint16_t out[WSMOD_SQUARE_NAME_MAX]) {
    static constexpr uint16_t LOW[] = u"_Low";
    constexpr size_t low_length = sizeof LOW / sizeof LOW[0] - 1;
    if (square.column < 0 || square.column >= MOST || square.row < 0 || square.row >= MOST) {
        return false;
    }
    size_t name_length = length_of(name);
    if (name_length > low_length &&
        memcmp(name + name_length - low_length, LOW, low_length * sizeof LOW[0]) == 0) {
        name_length -= low_length;
    }
    static const char digits[] = "0123456789abcdef";
    const uint16_t end[] = {
            u'.', (uint16_t)digits[square.row >> 4], (uint16_t)digits[square.row & 15],
            (uint16_t)digits[square.column >> 4], (uint16_t)digits[square.column & 15], u'.', u'a', u'r', u'e',
            u'a',
        };
    size_t length = 0;
    return name_length > 0 && append(out, &length, folder, length_of(folder)) && append(out, &length, u"\\", 1) &&
        append(out, &length, name, name_length) && append(out, &length, end, sizeof end / sizeof end[0]);
}
