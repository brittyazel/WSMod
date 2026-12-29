// closing.c - see closing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "closing.h"

#include "image.h"

#include "../hook.h"
#include "../log.h"

#include <stdint.h>

/// FUN_140012c10: takes down what the game has, after its loop.
///
/// @param game  The game's own object.
/// @return An HRESULT, passed on.
typedef uint64_t TakeDown(void* game);
static constexpr uint32_t TAKE_DOWN_RVA = 0x12c10;
#define TAKE_DOWN_START "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D 6C 24 C9"
static TakeDown take_down_detour;
static TakeDown* g_real_take_down;

/// FUN_140008490: frees its files and its memory, the last thing before the process ends.
///
/// @param unused  Passed on.
/// @param flags   Passed on.
typedef void FreeAll(void* unused, uint64_t flags);
static constexpr uint32_t FREE_ALL_RVA = 0x8490;
#define FREE_ALL_START "48 89 5C 24 10 57 48 83 EC 20 48 8B 1D ?? ?? ?? ?? 48 85 DB 74 12 48 8B CB E8"
static FreeAll free_all_detour;
static FreeAll* g_real_free_all;

static WSModClosing* g_closing; ///< Set during startup only.

/// Tells it, then goes on.
static uint64_t take_down_detour(void* game) {
    g_closing();
    return g_real_take_down(game);
}

/// The same.
static void free_all_detour(void* unused, const uint64_t flags) {
    g_closing();
    g_real_free_all(unused, flags);
}

/// Hooks both, or neither.
bool wsmod_closing_tell(WSModClosing* closing) {
    if (g_closing || !wsmod_game_image_matches_pattern(TAKE_DOWN_RVA, TAKE_DOWN_START) ||
        !wsmod_game_image_matches_pattern(FREE_ALL_RVA, FREE_ALL_START)) {
        wsmod_log("game/closing: %s", g_closing
                                          ? "only one can be told"
                                          : "the code that closes the game is not the build this knows");
        return false;
    }
    g_closing = closing;
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, TAKE_DOWN_RVA, (void*)take_down_detour, (void**)&g_real_take_down);
    wsmod_hook_list_add(&hooks, FREE_ALL_RVA, (void*)free_all_detour, (void**)&g_real_free_all);
    return wsmod_hook_list_install(&hooks, "game/closing");
}
