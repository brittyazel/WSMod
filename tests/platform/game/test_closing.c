// test_closing.c - host unit test of `game/closing`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/closing.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"

typedef uint64_t TakeDown(void* game);
typedef void FreeAll(void* unused, uint64_t flags);

static bool g_known; ///< It is the build it knows.
static TakeDown* g_take_down; ///< What the game's two functions run now.
static FreeAll* g_free_all;
static int g_step; ///< Counts what happens, to see the order.
static int g_told_at;
static int g_done_at;

void wsmod_log([[maybe_unused]] const char* format, ...) {}

bool wsmod_game_image_matches_pattern(const uint32_t rva, [[maybe_unused]] const char* pattern) {
    CHECK(rva == 0x12c10 || rva == 0x8490);
    return g_known;
}

/// The game's.
static uint64_t take_down(void* game) {
    CHECK(game == &g_step);
    g_step++;
    g_done_at = g_step;
    return 0x80004005;
}

/// The game's.
static void free_all(void* unused, const uint64_t flags) {
    CHECK(unused == &g_known && flags == 7);
    g_step++;
    g_done_at = g_step;
}

void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count] = target;
    list->count++;
}

bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    CHECK(list->count == 2 && list->targets[0].rva == 0x12c10 && list->targets[1].rva == 0x8490);
    g_take_down = (TakeDown*)list->targets[0].detour;
    g_free_all = (FreeAll*)list->targets[1].detour;
    *list->targets[0].original = (void*)take_down;
    *list->targets[1].original = (void*)free_all;
    return true;
}

/// Notes when it is told.
static void closing() {
    g_step++;
    g_told_at = g_step;
}

/// Runs the tests: another build is left alone; else it is told before each of the game's two, which get all they were
/// given and whose answer is passed on; and only one can be.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(!wsmod_closing_tell(closing) && !g_take_down);
    g_known = true;
    CHECK(wsmod_closing_tell(closing) && g_take_down && g_free_all);
    CHECK(g_take_down(&g_step) == 0x80004005 && g_told_at == 1 && g_done_at == 2);
    g_free_all(&g_known, 7);
    CHECK(g_told_at == 3 && g_done_at == 4);
    CHECK(!wsmod_closing_tell(closing));
    return check_report();
}
