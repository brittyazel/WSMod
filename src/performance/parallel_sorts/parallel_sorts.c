// parallel_sorts.c - sorting the render queue's and the scene's lists without the game's jobs (see parallel_sorts.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_sorts.h"

#include "options.h"
#include "queue_sort.h"
#include "scene_sort.h"

#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

/// How often debug_log_counts logs, in milliseconds.
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

static WSModParallelSortsOptions g_options;
static WSModFileSwitch g_off_switch;

/// Whether a thread is sorting: queue_sort keeps its arrays between calls, so only one thread is in it at a time.
static atomic_bool g_sorting;
static atomic_uint g_left_busy; ///< sorts left to the game because another thread was sorting

// changed only by the thread that holds g_sorting
static bool g_off;
static WSModQueueSortStats g_stats;
static int64_t g_sort_ticks;
/// Sorts left to the game because queue_sort did not know the comparison (or had no memory).
static uint64_t g_left_unknown;
static uint64_t g_left_off; ///< sorts left to the game while wsmod\parallel_sorts_off was there
static uint64_t g_next_log_ms;
/// Whether the scene's two list sorts are hooked (scene_sort).
static bool g_scene_sorts;

/// Logs what the sorts did since the last log, and starts counting again (debug_log_counts). Called by the thread
/// that holds g_sorting.
static void log_counts() {
    const uint64_t sorts = g_stats.sorts;
    wsmod_log("parallel_sorts: in 10 s, %llu lists sorted (%.0f items each), %.3f ms a sort (reading the keys %.3f), "
              "%.0f comparisons a sort, %.1f%% of them by the game's comparison; left to the game: %u (another "
              "thread was sorting), %llu (comparison not known, or no memory), %llu (off)%s",
              (unsigned long long)sorts, sorts ? (double)g_stats.items / (double)sorts : 0.0,
              sorts ? wsmod_clock_ms(g_sort_ticks) / (double)sorts : 0.0,
              sorts ? wsmod_clock_ms(g_stats.key_ticks) / (double)sorts : 0.0,
              sorts ? (double)g_stats.compares / (double)sorts : 0.0,
              g_stats.compares ? 100.0 * (double)g_stats.game_compares / (double)g_stats.compares : 0.0,
              atomic_exchange(&g_left_busy, 0), (unsigned long long)g_left_unknown, (unsigned long long)g_left_off,
              g_off ? "; OFF (wsmod\\parallel_sorts_off)" : "");
    if (g_options.debug_check) {
        wsmod_log("parallel_sorts: checked %llu neighbouring pairs against the game's comparison: %llu out of its "
                  "order",
                  (unsigned long long)g_stats.checked, (unsigned long long)g_stats.wrong);
    }
    if (g_scene_sorts) {
        WSModSceneSortStats scene;
        wsmod_scene_sort_take_stats(&scene);
        wsmod_log("parallel_sorts: in 10 s, %u scene lists sorted (%u not on the thread that renders), %.0f items "
                  "each, %u at most; %.3f ms a sort, %.3f ms the longest; left to the game (off): %u",
                  scene.sorts, scene.sorts_off_main, scene.sorts ? (double)scene.items / scene.sorts : 0.0,
                  scene.most_items, scene.sorts ? scene.ms / scene.sorts : 0.0, scene.longest_ms, scene.left);
        if (g_options.debug_check) {
            wsmod_log("parallel_sorts: checked %llu neighbouring pairs of the scene lists: %llu out of the "
                      "comparison's order, %llu broken links",
                      (unsigned long long)scene.checked, (unsigned long long)scene.wrong,
                      (unsigned long long)scene.broken);
        }
    }
    memset(&g_stats, 0, sizeof g_stats);
    g_sort_ticks = 0;
    g_left_unknown = 0;
    g_left_off = 0;
}

/// The render queue's sort (game/render_sort's handler): sorts the list with queue_sort, unless another thread is
/// sorting, the off switch is there, or queue_sort does not know the comparison (or has no memory); then the game sorts
/// it.
///
/// @param context  Unused.
/// @param list     The pass's item list.
/// @param sorters  The table of comparisons.
/// @param sorter   This pass's.
/// @param pass     A pointer to the pass's number.
/// @param count    The queue's item count for the pass.
/// @return True when it sorted the list.
static bool sort(void* context, void* list, void* sorters, void* sorter, void* pass, const int64_t count) {
    (void)context;
    (void)sorters;
    (void)count;
    if (atomic_exchange_explicit(&g_sorting, true, memory_order_acquire)) {
        atomic_fetch_add_explicit(&g_left_busy, 1, memory_order_relaxed);
        return false;
    }
    const uint64_t now = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now)) {
        g_off = g_off_switch.on;
        wsmod_scene_sort_set_off(g_off);
        wsmod_log("parallel_sorts: %s", g_off
                                            ? "off (wsmod\\parallel_sorts_off is there): the game sorts"
                                            : "on again");
    }
    bool sorted = false;
    if (g_off) {
        g_left_off++;
    }
    else {
        // timed and counted only for debug_log_counts: a clock read costs ~70 ns under Wine
        const bool counting = g_options.debug_log_counts;
        const int64_t start = counting ? wsmod_clock_ticks() : 0;
        sorted = wsmod_queue_sort(list, sorter, pass, counting ? &g_stats : nullptr);
        if (counting) {
            g_sort_ticks += wsmod_clock_ticks() - start;
        }
        if (!sorted) {
            g_left_unknown++;
        }
        else if (g_options.debug_check) {
            wsmod_queue_sort_check(&g_stats); // after the timing: it is not part of the sort
        }
    }
    if (g_options.debug_log_counts && now >= g_next_log_ms) {
        g_next_log_ms = now + LOG_INTERVAL_MS;
        log_counts();
    }
    atomic_store_explicit(&g_sorting, false, memory_order_release);
    return sorted;
}

/// Reads the settings, checks the game's comparisons, then registers the handler.
///
/// @param settings  The [parallel_sorts] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_parallel_sorts_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("parallel_sorts: [parallel_sorts] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_queue_sort_known()) {
        wsmod_log("parallel_sorts: the render queue's comparisons are not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\parallel_sorts_off", 1000)) {
        wsmod_log("parallel_sorts: no off switch (the path could not be made)");
    }
    else if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        g_off = g_off_switch.on;
    }
    g_next_log_ms = GetTickCount64() + LOG_INTERVAL_MS;
    const WSModRenderSortHandler handler = {.sort = sort};
    if (!wsmod_render_sort_handle(&handler)) {
        wsmod_log("parallel_sorts: the render queue's sort could not be hooked, nothing changed");
        return;
    }
    // the scene's lists: the off switch reaches them through the render queue's handler, which runs every frame
    wsmod_scene_sort_set_off(g_off);
    if (!wsmod_scene_sort_known()) {
        wsmod_log("parallel_sorts: the scene's list sorts are not the build this knows; they stay the game's");
    }
    else if (!wsmod_scene_sort_install(g_options.debug_log_counts, g_options.debug_check)) {
        wsmod_log("parallel_sorts: the scene's list sorts could not be hooked; they stay the game's");
    }
    else {
        g_scene_sorts = true;
    }
    wsmod_log("parallel_sorts: %s sorted without the game's jobs%s%s%s",
              g_scene_sorts ? "the render queue and the scene's two lists are" : "the render queue is",
              g_off ? "; off for now (wsmod\\parallel_sorts_off is there)" : "",
              g_options.debug_log_counts ? "; the counts are logged every 10 s" : "",
              g_options.debug_check ? "; each sort's order is checked" : "");
}

const WSModFeature wsmod_parallel_sorts_feature = {
        .name = "parallel_sorts",
        .enabled_by_default = false,
        .description = WSMOD_PARALLEL_SORTS_DESCRIPTION,
        .default_settings = nullptr,
        .diagnostics_settings = WSMOD_PARALLEL_SORTS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_SORTS_KEYS,
        .apply = apply,
    };
