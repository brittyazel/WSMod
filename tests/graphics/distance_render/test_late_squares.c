// test_late_squares.c - host unit tests of `distance_render`'s `late_squares`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/late_squares.h"

static constexpr float VIEW_M = 600.0f;

/// Makes the room of a thing.
///
/// @param west   Where it begins along x.
/// @param east   And ends.
/// @param north  Where it begins along z.
/// @param south  And ends.
/// @return It.
static WSModBody body_of(const float west, const float east, const float north, const float south) {
    const WSModBody body = {.min = {west, 0.0f, north}, .max = {east, 10.0f, south}};
    return body;
}

/// A thing on one square is there once that is finished, and none is missed with no square late.
static void test_one_square() {
    const WSModViewpoint from = {};
    const WSModBody body = body_of(330.0f, 340.0f, -20.0f, -10.0f); // column 10, row -1 from the middle
    WSModLateSquares late;
    wsmod_late_squares_clear(&late);
    CHECK(wsmod_late_squares_has(&late, &from, VIEW_M, &body));
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 11, WSMOD_GROUND_MIDDLE - 1);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 10, WSMOD_GROUND_MIDDLE);
    CHECK(wsmod_late_squares_has(&late, &from, VIEW_M, &body));
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 10, WSMOD_GROUND_MIDDLE - 1);
    CHECK(!wsmod_late_squares_has(&late, &from, VIEW_M, &body));
    wsmod_late_squares_clear(&late);
    CHECK(wsmod_late_squares_has(&late, &from, VIEW_M, &body));
}

/// A thing on several comes with the first of them...
static void test_several() {
    const WSModViewpoint from = {};
    const WSModBody body = body_of(330.0f, 370.0f, 5.0f, 40.0f); // columns 10 and 11, rows 0 and 1
    WSModLateSquares late;
    wsmod_late_squares_clear(&late);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 10, WSMOD_GROUND_MIDDLE);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 11, WSMOD_GROUND_MIDDLE);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 10, WSMOD_GROUND_MIDDLE + 1);
    CHECK(wsmod_late_squares_has(&late, &from, VIEW_M, &body));
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 11, WSMOD_GROUND_MIDDLE + 1);
    CHECK(!wsmod_late_squares_has(&late, &from, VIEW_M, &body));
}

/// ...but not with one behind the view distance: the game does not list that.
static void test_view_distance() {
    const WSModViewpoint from = {.middle = {995.0f, 0.0f, -1000.0f}};
    const WSModBody body = body_of(1590.0f, 1700.0f, -1010.0f, -1005.0f); // only column 49 is within 600 m
    WSModLateSquares late;
    wsmod_late_squares_clear(&late);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 49, WSMOD_GROUND_MIDDLE - 32);
    CHECK(!wsmod_late_squares_has(&late, &from, VIEW_M, &body));
    CHECK(wsmod_late_squares_has(&late, &from, VIEW_M + 10.0f, &body));
    // slantwise only the first of its four squares is: its corner is 588 m away, those of the next two 611 m
    const WSModViewpoint middle = {};
    const WSModBody slantwise = body_of(430.0f, 470.0f, 430.0f, 470.0f);
    wsmod_late_squares_clear(&late);
    wsmod_late_squares_add(&late, WSMOD_GROUND_MIDDLE + 13, WSMOD_GROUND_MIDDLE + 13);
    CHECK(!wsmod_late_squares_has(&late, &middle, VIEW_M, &slantwise));
}

int main() {
    test_one_square();
    test_several();
    test_view_distance();
    return check_report();
}
