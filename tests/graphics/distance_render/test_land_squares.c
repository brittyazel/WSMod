// test_land_squares.c - host unit tests of `distance_render`'s `land_squares`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/land_squares.h"

/// Compares a name with a plain text.
///
/// @param name  The name.
/// @param text  The text.
/// @return True if they are the same.
static bool is(const uint16_t* name, const char* text) {
    size_t i = 0;
    while (text[i] != '\0' && name[i] == (unsigned char)text[i]) {
        i++;
    }
    return text[i] == '\0' && name[i] == 0;
}

/// Gallow in Algoroc stands in the square 3848, and the names are as the game makes them.
static void test_names() {
    uint16_t name[WSMOD_SQUARE_NAME_MAX];
    const WSModSquare gallow = wsmod_square_at(4148.7f, -4040.6f);
    CHECK(gallow.column == 0x48 && gallow.row == 0x38);
    CHECK(wsmod_square_file_name(u"Map\\Eastern", u"Eastern_Low", gallow, name));
    CHECK(is(name, "Map\\Eastern\\Eastern.3848.area"));
    const WSModSquare other = {.column = 0x0a, .row = 0x7f};
    CHECK(wsmod_square_file_name(u"M", u"Low", other, name) && is(name, "M\\Low.7f0a.area"));
    const WSModSquare outside[] = {{-1, 5}, {5, -1}, {128, 5}, {5, 128}};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        CHECK(!wsmod_square_file_name(u"M", u"N", outside[i], name));
    }
    CHECK(!wsmod_square_file_name(u"M", u"", other, name));
    uint16_t longest[WSMOD_SQUARE_NAME_MAX];
    for (size_t i = 0; i < WSMOD_SQUARE_NAME_MAX; i++) {
        longest[i] = u'a';
    }
    longest[WSMOD_SQUARE_NAME_MAX - 1] = 0;
    CHECK(!wsmod_square_file_name(longest, u"N", other, name)); // no room
    longest[WSMOD_SQUARE_NAME_MAX - 1 - 12] = 0; // room for "\\N.7f0a.area" and an end, exactly
    CHECK(wsmod_square_file_name(longest, u"N", other, name));
    longest[WSMOD_SQUARE_NAME_MAX - 1 - 12] = u'a';
    longest[WSMOD_SQUARE_NAME_MAX - 1 - 11] = 0;
    CHECK(!wsmod_square_file_name(longest, u"N", other, name));
}

/// All land the game draws is in the squares around, wherever the camera is; each has a place of its own, and keeps it
/// as the camera moves on.
static void test_places() {
    for (float at = -3000.0f; at < 3000.0f; at += 37.0f) {
        WSModSquare first;
        wsmod_squares_around(at, -at, &first);
        const WSModSquare least = wsmod_square_at(at - 2048.0f, -at - 2048.0f);
        const WSModSquare most = wsmod_square_at(at + 2048.0f, -at + 2048.0f);
        CHECK(least.column >= first.column && least.row >= first.row);
        CHECK(most.column < first.column + WSMOD_SQUARES_ACROSS && most.row < first.row + WSMOD_SQUARES_ACROSS);
        bool taken[WSMOD_SQUARES] = {};
        for (size_t place = 0; place < WSMOD_SQUARES; place++) {
            const WSModSquare square = wsmod_square_in_place(place, first);
            CHECK(square.column >= first.column && square.column < first.column + WSMOD_SQUARES_ACROSS);
            CHECK(square.row >= first.row && square.row < first.row + WSMOD_SQUARES_ACROSS);
            CHECK(wsmod_square_place(square) == place);
            taken[place] = true;
        }
        for (size_t place = 0; place < WSMOD_SQUARES; place++) {
            CHECK(taken[place]);
        }
    }
    const WSModSquare middle = {.column = 64, .row = 65};
    CHECK(wsmod_square_place(middle) == 54); // where the shader looks: the rests by 10
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_names();
    test_places();
    return check_report();
}
