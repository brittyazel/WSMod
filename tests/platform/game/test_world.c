// test_world.c - host unit tests of `game/world` and `game/model_layout`: where the player is, on foot and on a mount
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/image.h"
#include "platform/game/model_layout.h"
#include "platform/game/world.h"
#include "utils/fields.h"

#include <string.h>

/// What the game has (build 16042): the world with the player's unit, that with its character, that with its model.
static uint8_t g_global[8];
static uint8_t g_world[0x7300];
static uint8_t g_unit[0x1700];
static uint8_t g_character[0x450];
static uint8_t g_models[3][0x640];

/// Where the pointer to the world is.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    CHECK(rva == 0xc65898);
    return g_global;
}

/// Sets a model's place, and what it is attached to.
///
/// @param model   The model.
/// @param x       Its place: x, 2x, and 3x.
/// @param parent  What it is attached to, or nullptr.
static void set_model(uint8_t* model, const float x, const uint8_t* parent) {
    const float place[3] = {x, 2.0f * x, 3.0f * x};
    memcpy(model + 0x80, place, sizeof place);
    wsmod_set_pointer_at(model + 0x4c0, parent);
}

/// Whether the player is found at a place.
///
/// @param x  The place: x, 2x, and 3x.
/// @return True if so.
static bool player_at(const float x) {
    float at[3] = {};
    return wsmod_world_player_place(at) && at[0] == x && at[1] == 2.0f * x && at[2] == 3.0f * x;
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    float at[3];
    CHECK(!wsmod_world_player_place(at)); // no world
    wsmod_set_pointer_at(g_global, g_world);
    CHECK(!wsmod_world_player_place(at)); // no player
    wsmod_set_pointer_at(g_world + 0x78, g_unit);
    CHECK(!wsmod_world_player_place(at)); // no character
    wsmod_set_pointer_at(g_unit + 0x16f0, g_character);
    CHECK(!wsmod_world_player_place(at)); // no model
    wsmod_set_pointer_at(g_character + 0x20, g_models[0]);

    set_model(g_models[0], 100.0f, nullptr);
    CHECK(player_at(100.0f));
    // a rider's own place is counted from the mount
    set_model(g_models[0], 0.0f, g_models[1]);
    set_model(g_models[1], 200.0f, nullptr);
    CHECK(player_at(200.0f));
    // as is a mount's that is carried itself
    set_model(g_models[1], 1.0f, g_models[2]);
    set_model(g_models[2], 300.0f, nullptr);
    CHECK(player_at(300.0f));
    // attached in a circle: it comes to an end
    set_model(g_models[2], 300.0f, g_models[0]);
    CHECK(wsmod_world_player_place(at));
    return check_report();
}
