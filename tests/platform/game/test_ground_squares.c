// test_ground_squares.c - host unit tests of `game/ground_squares`, on a scene made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/ground_squares.h"

#include <string.h>

/// A table with room for 4 columns and 3 rows, in which columns 6 to 8 and rows 5 and 6 are loaded.
static constexpr int32_t LOADED[4] = {6, 5, 9, 7};
static constexpr int32_t ROOM[2] = {4, 3};
static uint8_t g_squares[12];
static const uint8_t* g_table[12];
static uint8_t g_scene[0x900];

/// Writes a part of the scene.
static void put(const size_t at, const void* from, const size_t size) {
    memcpy(g_scene + at, from, size);
}

/// Each square is where the remainders of its row and column say.
static void test_loaded() {
    CHECK(wsmod_ground_square(g_scene, 6, 5) == &g_squares[2 * 4 + 2]);
    CHECK(wsmod_ground_square(g_scene, 8, 5) == &g_squares[2 * 4 + 0]);
    CHECK(wsmod_ground_square(g_scene, 7, 6) == &g_squares[0 * 4 + 3]);
}

/// Outside of what is loaded there is another square in the place, or none.
static void test_not_loaded() {
    CHECK(!wsmod_ground_square(g_scene, 5, 5) && !wsmod_ground_square(g_scene, 9, 5));
    CHECK(!wsmod_ground_square(g_scene, 6, 4) && !wsmod_ground_square(g_scene, 6, 7));
    const int32_t from_below[4] = {-3, -3, 9, 7};
    put(WSMOD_SCENE_LOADED, from_below, sizeof from_below);
    CHECK(!wsmod_ground_square(g_scene, -1, 5) && !wsmod_ground_square(g_scene, 6, -1));
    put(WSMOD_SCENE_LOADED, LOADED, sizeof LOADED);
    g_table[2 * 4 + 2] = nullptr;
    CHECK(!wsmod_ground_square(g_scene, 6, 5));
}

/// Before the scene has its table there is nothing.
static void test_no_table() {
    const int32_t none[2] = {};
    put(0x89c, none, sizeof none);
    CHECK(!wsmod_ground_square(g_scene, 7, 6));
    put(0x89c, ROOM, sizeof ROOM);
    CHECK(wsmod_ground_square(g_scene, 7, 6));
    memset(g_scene + 0x8e0, 0, sizeof(void*));
    CHECK(!wsmod_ground_square(g_scene, 7, 6));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    for (size_t i = 0; i < 12; i++) {
        g_table[i] = &g_squares[i];
    }
    const void* table = g_table;
    put(WSMOD_SCENE_LOADED, LOADED, sizeof LOADED);
    put(0x89c, ROOM, sizeof ROOM);
    put(0x8e0, &table, sizeof table);
    test_loaded();
    test_not_loaded();
    test_no_table();
    return check_report();
}
