// test_pass_run.c - tests of `game/pass_run`: who draws a pass, and a list that must not be sorted
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game: it keeps the detour pass_run asks
// to install, and its runner sorts a pass's list the first time as the game's does.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/image.h"
#include "platform/game/pass_run.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <stdint.h>
#include <string.h>

/// Where the queue keeps which passes' lists are sorted (a bit each).
static constexpr size_t QUEUE_SORTED = 0x38;
static constexpr int32_t PASS = 2;
static constexpr uint32_t MASK = 0x10;
/// The call that runs the world's shadow map's pass.
static constexpr uint32_t SHADOW_SITE = 0x361395;

static uint8_t g_queue[0x100];
static unsigned g_run; ///< Calls of the game's runner,
static unsigned g_sorted; ///< those that sorted the list,
static unsigned g_drawn; ///< and calls of the feature that draws the passes.
static uint32_t g_site; ///< What that was told.

/// Logs nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// The build this knows.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return true;
}

/// Not asked for in this test: nothing calls the detour.
uint32_t wsmod_game_image_rva_of([[maybe_unused]] const void* address) {
    return 0;
}

/// The queue's bits for the passes sorted.
///
/// @return Them.
static uint64_t sorted_bits() {
    uint64_t bits;
    memcpy(&bits, g_queue + QUEUE_SORTED, sizeof bits);
    return bits;
}

/// The game's runner: sorts the pass's list, and marks it sorted, unless it is.
///
/// @param queue  The queue.
/// @param pass   The pass.
/// @param mask   Which items.
/// @return 7, to see it handed on.
static uint64_t game_pass_run(void* queue, const int32_t pass, const uint32_t mask) {
    CHECK(queue == g_queue && pass == PASS && mask == MASK);
    g_run++;
    const uint64_t bit = (uint64_t)1 << pass;
    uint64_t bits = sorted_bits();
    if ((bits & bit) == 0) {
        g_sorted++;
        bits |= bit;
        memcpy(g_queue + QUEUE_SORTED, &bits, sizeof bits);
    }
    return 7;
}

/// Hands out the stand-in.
bool wsmod_hook_install([[maybe_unused]] const uint32_t rva, [[maybe_unused]] void* detour, void** original) {
    *original = (void*)game_pass_run;
    return true;
}

/// As parallel_draws: notes what it is told, and runs the game's runner.
///
/// @param queue  The queue.
/// @param pass   The pass.
/// @param mask   Which items.
/// @param site   Which of the game's passes this is.
/// @return 8, to see it handed on.
static uint64_t draw(void* queue, const int32_t pass, const uint32_t mask, const uint32_t site) {
    g_drawn++;
    g_site = site;
    CHECK(wsmod_pass_run_game(queue, pass, mask) == 7);
    return 8;
}

/// Nothing to do around the pass.
///
/// @param queue  Unused.
/// @param pass   Unused.
/// @param mask   Unused.
/// @return True.
static bool before([[maybe_unused]] void* queue, [[maybe_unused]] const int32_t pass,
                   [[maybe_unused]] const uint32_t mask) {
    return true;
}

/// As before.
///
/// @param queue  Unused.
/// @param pass   Unused.
/// @param mask   Unused.
static void after([[maybe_unused]] void* queue, [[maybe_unused]] const int32_t pass,
                  [[maybe_unused]] const uint32_t mask) {
}

/// A shortened list is never sorted, and the queue's marks are what they were after; it is drawn by the game's runner,
/// or by the feature that draws the passes once there is one.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const WSModShadowPassSplit split = {.before = before, .after = after};
    CHECK(wsmod_pass_run_split_shadows(&split));
    constexpr uint64_t others = 0x41;
    memcpy(g_queue + QUEUE_SORTED, &others, sizeof others);

    CHECK(wsmod_pass_run_shadows_unsorted(g_queue, PASS, MASK) == 7);
    CHECK(g_run == 1 && g_sorted == 0 && g_drawn == 0 && sorted_bits() == others);

    CHECK(wsmod_pass_run_draw_with(draw));
    CHECK(wsmod_pass_run_shadows_unsorted(g_queue, PASS, MASK) == 8);
    CHECK(g_run == 2 && g_sorted == 0 && g_drawn == 1 && g_site == SHADOW_SITE && sorted_bits() == others);

    CHECK(wsmod_pass_run_game_unsorted(g_queue, PASS, MASK) == 7);
    CHECK(g_run == 3 && g_sorted == 0 && g_drawn == 1 && sorted_bits() == others);

    CHECK(wsmod_pass_run_game(g_queue, PASS, MASK) == 7); // as the game does: sorted now
    CHECK(g_sorted == 1);
    return check_report();
}
