// test_shadow_distance.c - host unit tests of `shadows`' `shadow_distance`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/shadow_distance.h"

#include <math.h>
#include <string.h>

/// The world to the game's shadow map, as it had it but for the place (178.5 m along a row across the map).
static constexpr float GAME[4][4] = {
        {0.00915f, 0.0f, 0.0f, 0.0f}, {0.00647f, -0.00647f, -0.00087f, 0.0f}, {0.0f, -0.00915f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.9f, 1.0f},
    };

/// Where the camera is for a place in the map.
///
/// @param u    The place, from 0 to 1 across the map,
/// @param v    and down it.
/// @param eye  Receives it.
static void eye_at(const float u, const float v, float eye[3]) {
    eye[0] = (2.0f * u - 1.0f) / GAME[0][0];
    eye[1] = 0.0f;
    eye[2] = (1.0f - 2.0f * v) / GAME[2][1];
}

/// As far as wanted where the map goes that far; else 90% of the way to its nearest side, in steps of 2 m; never less
/// than the game's own.
static void test_distance() {
    float eye[3];
    eye_at(0.5f, 0.5f, eye); // 89 m to every side: 80 m of the way
    CHECK(wsmod_shadow_distance_in(GAME, eye, 70.0f) == 70.0f);
    CHECK(wsmod_shadow_distance_in(GAME, eye, 100.0f) == 80.0f);
    CHECK(wsmod_shadow_distance_in(GAME, eye, 45.0f) == WSMOD_SHADOW_DISTANCE_GAME_M);
    // as the game had it: 0.337 of the map's 178.5 m from its right side, 60.2 m; the sides are told apart
    const float places[4][2] = {{0.663f, 0.615f}, {0.337f, 0.615f}, {0.615f, 0.663f}, {0.615f, 0.337f}};
    for (int i = 0; i < 4; i++) {
        eye_at(places[i][0], places[i][1], eye);
        CHECK(wsmod_shadow_distance_in(GAME, eye, 70.0f) == 54.0f);
        CHECK(wsmod_shadow_distance_in(GAME, eye, 50.0f) == 50.0f);
    }
    eye_at(0.95f, 0.5f, eye); // near a side, and past it
    CHECK(wsmod_shadow_distance_in(GAME, eye, 70.0f) == WSMOD_SHADOW_DISTANCE_GAME_M);
    eye_at(1.2f, 0.5f, eye);
    CHECK(wsmod_shadow_distance_in(GAME, eye, 70.0f) == WSMOD_SHADOW_DISTANCE_GAME_M);
}

/// A matrix that is no such map says nothing.
static void test_none() {
    constexpr float eye[3] = {};
    constexpr float zero[4][4] = {};
    CHECK(wsmod_shadow_distance_in(zero, eye, 70.0f) == 0.0f);
    float perspective[4][4];
    memcpy(perspective, GAME, sizeof perspective);
    perspective[2][3] = 1.0f;
    CHECK(wsmod_shadow_distance_in(perspective, eye, 70.0f) == 0.0f);
    const float nowhere[3] = {NAN, 0.0f, 0.0f};
    CHECK(wsmod_shadow_distance_in(GAME, nowhere, 70.0f) <= WSMOD_SHADOW_DISTANCE_GAME_M);
}

/// What is asked for is kept from map to map.
static void test_kept() {
    CHECK(wsmod_shadow_distance() == 0.0f);
    float eye[3];
    eye_at(0.5f, 0.5f, eye);
    wsmod_shadow_distance_want(60.0f);
    wsmod_shadow_distance_map_drawn(GAME, eye);
    CHECK(wsmod_shadow_distance() == 60.0f);
    eye_at(0.663f, 0.615f, eye);
    wsmod_shadow_distance_map_drawn(GAME, eye);
    CHECK(wsmod_shadow_distance() == 54.0f);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_kept();
    test_distance();
    test_none();
    return check_report();
}
