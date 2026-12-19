// test_near_characters.c - host unit tests of `shadows`' `near_characters`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/game_rows.h"
#include "graphics/shadows/near_characters.h"

/// A character's first bone, taken through a light matrix made from the lighting's rows, comes back at its view-space
/// place; the player is the nearest body on the screen's middle line, not one off to the side or behind the camera; the
/// radius is inclusive.
static void test_near_characters() {
    // a light matrix to clip space that agrees with GAME_ROWS for a camera at the world's origin (view = world)
    float light[4][4] = {{0}};
    for (int i = 0; i < 3; i++) {
        light[0][i] = 2 * GAME_ROWS[0][i];
        light[1][i] = -2 * GAME_ROWS[1][i];
        light[2][i] = GAME_ROWS[2][i];
    }
    light[0][3] = 2 * GAME_ROWS[0][3] - 1;
    light[1][3] = 1 - 2 * GAME_ROWS[1][3];
    light[2][3] = GAME_ROWS[2][3];
    light[3][3] = 1;
    constexpr float bone[3][4] = {{0.2f, 0, 0, 1.5f}, {0, 1, 0, -1.2f}, {0, 0, 1, -9.0f}}; // rotation is ignored
    float view[3];
    CHECK(wsmod_near_characters_view(light, bone, GAME_ROWS, view));
    CHECK(near(view[0], 1.5f, 0.01f) && near(view[1], -1.2f, 0.01f) && near(view[2], -9.0f, 0.01f));
    // a w of 2 throughout is the same point
    float doubled[4][4];
    for (int r = 0; r < 4; r++) {
        for (int i = 0; i < 4; i++) {
            doubled[r][i] = 2 * light[r][i];
        }
    }
    CHECK(wsmod_near_characters_view(doubled, bone, GAME_ROWS, view) && near(view[2], -9.0f, 0.01f));
    constexpr float flat[4][4] = {{0}};
    CHECK(!wsmod_near_characters_view(flat, bone, GAME_ROWS, view)); // w of 0
    CHECK(!wsmod_near_characters_view(light, bone, flat, view)); // rows that cannot be inverted

    constexpr float bodies[][3] = {
            {4.0f, -1, -3}, // off to the side
            {0.3f, -1.5f, 2.0f}, // behind the camera
            {-0.4f, -1.4f, -8.0f}, // the player
            {0.2f, -1.0f, -20.0f}, // further along the same line
            {0.06f, -6.57f, -7.43f}, // low on the screen, nearer the camera (seen in game, 2026-12-16)
            {-1.3f, -9.07f, -3.6f}, // the same
        };
    CHECK(wsmod_near_characters_player(bodies, 6) == 2);
    CHECK(wsmod_near_characters_player(bodies, 2) == -1);
    CHECK(wsmod_near_characters_player(bodies, 0) == -1);
    constexpr float centre[3] = {0, 0, -8};
    constexpr float edge[3] = {0, 6, -8};
    constexpr float past[3] = {0, 6.01f, -8};
    CHECK(wsmod_near_characters_within(edge, centre, 6) && !wsmod_near_characters_within(past, centre, 6));
}

/// Runs test_near_characters.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_near_characters();
    return check_report();
}
