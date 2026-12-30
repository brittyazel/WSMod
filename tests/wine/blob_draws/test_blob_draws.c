// test_blob_draws.c - tests of `shadows`' `blob_draws`: the blobs' draws are left out only while the
// game draws its shadow map
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps the detour blob_draws asks
// to install and calls it as the game would.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_switch.h"
#include "graphics/shadows/blob_draws.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

typedef uint64_t DrawBlobs(uint8_t* scene, uint64_t passed_on, uint32_t kind);

static DrawBlobs* g_draw_blobs;
static bool g_known;
static unsigned g_drawn; ///< Calls of the game's own function.
static uint8_t g_scene[16];

/// As g_known says.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return g_known;
}

/// The game's own draws: counted, with every argument as it was given.
///
/// @param scene      The scene.
/// @param passed_on  Handed on.
/// @param kind       The kind of decal.
/// @return 9, to see it handed on.
static uint64_t game_draw_blobs(uint8_t* scene, const uint64_t passed_on, const uint32_t kind) {
    CHECK(scene == g_scene && passed_on == 0x123456789abcu && kind == 13);
    g_drawn++;
    return 9;
}

/// Keeps the detour.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x364970);
    g_draw_blobs = (DrawBlobs*)detour;
    *original = (void*)game_draw_blobs;
    return true;
}

/// Calls it as the game does.
///
/// @return Whether the game's own draws ran; checks the result either way.
static bool draws() {
    const unsigned before = g_drawn;
    const uint64_t result = g_draw_blobs(g_scene, 0x123456789abcu, 13);
    const bool drawn = g_drawn != before;
    CHECK(result == (drawn ? 9u : 0u));
    return drawn;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    wsmod_blob_draws_install();
    CHECK(!g_draw_blobs); // another build: left alone
    g_known = true;
    wsmod_blob_draws_install();
    if (g_draw_blobs) {
        CHECK(draws()); // no shadow map yet
        wsmod_blob_draws_map_bound(GetTickCount64());
        CHECK(!draws());
        stand_in_switch_put(true);
        CHECK(draws());
        stand_in_switch_put(false);
        CHECK(!draws());
        wsmod_blob_draws_map_bound(GetTickCount64() - 900); // a hitch
        CHECK(!draws());
        wsmod_blob_draws_map_bound(GetTickCount64() - 1100); // the game's shadows were turned off
        CHECK(draws());
        wsmod_blob_draws_map_bound(GetTickCount64());
        CHECK(!draws());
    }
    else {
        CHECK(false);
    }
    return check_report();
}
