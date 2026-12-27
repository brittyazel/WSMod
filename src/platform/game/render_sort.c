// render_sort.c - the hook on the render queue's sort (see render_sort.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "render_sort.h"

#include "image.h"

#include "../clock.h"
#include "../hook.h"
#include "../log.h"

// RVA from the decompilation of the 2018 client (build 16042), with the bytes expected at its start
static constexpr uint32_t SORT_RVA = 0x7c2470;
#define SORT_PROLOGUE "48 89 54 24 10 48 89 4C 24 08 55 48 8D 6C 24 B1"

/// FUN_1407c2470: sorts the item list at `list` with `sorter`, one of the table `sorters` holds for each pass, for
/// pass `pass` (a pointer to its number); `count` is the queue's item count for it (queue +0x40 + 8 * pass). Sorts
/// pieces as jobs, merges them as jobs, and waits for them.
typedef void QueueSort(void* list, void* sorters, void* sorter, void* pass, int64_t count);

// declared through the type, so the compiler checks that the detour matches the game's function
static QueueSort sort_detour;

static QueueSort* g_real_sort;
static bool g_installed;
static thread_local WSModRenderSortTally g_tally;

/// Replacement for the render queue's sort: the game's, its call and time added to the calling thread's tally.
///
/// @param list     The pass's item list.
/// @param sorters  The table of comparisons, one for each pass.
/// @param sorter   This pass's.
/// @param pass     A pointer to the pass's number.
/// @param count    The queue's item count for the pass.
static void sort_detour(void* list, void* sorters, void* sorter, void* pass, const int64_t count) {
    const int64_t start = wsmod_clock_ticks();
    g_real_sort(list, sorters, sorter, pass, count);
    g_tally.calls++;
    g_tally.ticks += wsmod_clock_ticks() - start;
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    if (g_installed) {
        return true;
    }
    if (!wsmod_game_image_matches_pattern(SORT_RVA, SORT_PROLOGUE)) {
        wsmod_log("game/render_sort: the render queue's sort is not where this build expects, nothing hooked");
        return false;
    }
    if (!wsmod_hook_install(SORT_RVA, (void*)sort_detour, (void**)&g_real_sort)) {
        wsmod_log("game/render_sort: hooking the render queue's sort failed");
        return false;
    }
    g_installed = true;
    return true;
}

/// Installs the hook the first time.
bool wsmod_render_sort_time() {
    return install_hook();
}

/// The calling thread's tally.
WSModRenderSortTally wsmod_render_sort_tally() {
    return g_tally;
}
