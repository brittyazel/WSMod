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
static WSModRenderSortHandler g_handlers[WSMOD_MAX_RENDER_SORT_HANDLERS];
static size_t g_handler_count;
static bool g_installed;
static thread_local WSModRenderSortTally g_tally;

/// Replacement for the render queue's sort: the handlers in order, until one deals with the list; else the game's.
/// Adds the call and its time to the calling thread's tally.
///
/// @param list     The pass's item list.
/// @param sorters  The table of comparisons, one for each pass.
/// @param sorter   This pass's.
/// @param pass     A pointer to the pass's number.
/// @param count    The queue's item count for the pass.
static void sort_detour(void* list, void* sorters, void* sorter, void* pass, const int64_t count) {
    const int64_t start = wsmod_clock_ticks();
    bool dealt_with = false;
    for (size_t i = 0; i < g_handler_count && !dealt_with; i++) {
        dealt_with = g_handlers[i].sort(g_handlers[i].context, list, sorters, sorter, pass, count);
    }
    if (!dealt_with) {
        g_real_sort(list, sorters, sorter, pass, count);
    }
    g_tally.calls++;
    g_tally.ticks += wsmod_clock_ticks() - start;
}

/// By the sort's first bytes, until the hook is over them.
bool wsmod_render_sort_known() {
    return g_installed || wsmod_game_image_matches_pattern(SORT_RVA, SORT_PROLOGUE);
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    if (g_installed) {
        return true;
    }
    if (!wsmod_render_sort_known()) {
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

/// Adds the handler to the list and installs the hook if this is the first. Handlers are only added during startup
/// (the features' apply, on the main thread, before the game renders), so the detour reads the list without a lock.
bool wsmod_render_sort_handle(const WSModRenderSortHandler* handler) {
    if (g_handler_count >= WSMOD_MAX_RENDER_SORT_HANDLERS) {
        wsmod_log("game/render_sort: too many handlers");
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_handlers[g_handler_count++] = *handler;
    return true;
}

/// The calling thread's tally.
WSModRenderSortTally wsmod_render_sort_tally() {
    return g_tally;
}
