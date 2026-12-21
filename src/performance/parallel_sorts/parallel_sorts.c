// parallel_sorts.c - sorting the scene's two lists without the game's jobs (see parallel_sorts.h), with the off
// switch and the counts on a thread of their own
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_sorts.h"

#include "options.h"
#include "scene_sort.h"

#include "../../platform/files.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

/// How often the off switch is looked for, in milliseconds.
static constexpr DWORD SWITCH_INTERVAL_MS = 1000;
/// How often debug_log_counts logs, in switch looks.
static constexpr uint32_t LOOKS_PER_LOG = 10;

static WSModParallelSortsOptions g_options;
static WSModFileSwitch g_off_switch;

/// Logs what the scene's sorts did since the last log (debug_log_counts), and starts counting again.
static void log_counts() {
    WSModSceneSortStats scene;
    wsmod_scene_sort_take_stats(&scene);
    wsmod_log("parallel_sorts: in 10 s, %u scene lists sorted (%u not on the thread that renders), %.0f items each, %u "
              "at most; %.3f ms a sort, %.3f ms the longest; left to the game (off): %u",
              scene.sorts, scene.sorts_off_main, scene.sorts ? (double)scene.items / scene.sorts : 0.0,
              scene.most_items, scene.sorts ? scene.ms / scene.sorts : 0.0, scene.longest_ms, scene.left);
    if (g_options.debug_check) {
        wsmod_log("parallel_sorts: checked %llu neighbouring pairs of the scene lists: %llu out of the comparison's "
                  "order, %llu broken links",
                  (unsigned long long)scene.checked, (unsigned long long)scene.wrong,
                  (unsigned long long)scene.broken);
    }
}

/// The feature's thread: looks for wsmod\parallel_sorts_off once a second and hands the sorts to the game while it is
/// there; with debug_log_counts, logs the counts every 10 seconds. Runs as long as the process.
///
/// @param unused  Nothing.
/// @return Never returns.
[[noreturn]] static DWORD WINAPI watch_loop([[maybe_unused]] void* unused) {
    uint32_t looks = 0;
    for (;;) {
        Sleep(SWITCH_INTERVAL_MS);
        if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
            wsmod_scene_sort_set_off(g_off_switch.on);
            wsmod_log("parallel_sorts: %s", g_off_switch.on
                                                ? "off (wsmod\\parallel_sorts_off is there): the game sorts"
                                                : "on again");
        }
        if (g_options.debug_log_counts && ++looks == LOOKS_PER_LOG) {
            looks = 0;
            log_counts();
        }
    }
}

/// Reads the settings, checks the scene's two sorts, hooks them, then starts the thread for the off switch and the
/// counts.
///
/// @param settings  The [parallel_sorts] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_parallel_sorts_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("parallel_sorts: [parallel_sorts] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_scene_sort_known()) {
        wsmod_log("parallel_sorts: the scene's list sorts are not the build this knows, nothing changed");
        return;
    }
    bool off = false;
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\parallel_sorts_off", SWITCH_INTERVAL_MS)) {
        wsmod_log("parallel_sorts: no off switch (the path could not be made)");
    }
    else if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        off = g_off_switch.on;
    }
    wsmod_scene_sort_set_off(off);
    if (!wsmod_scene_sort_install(g_options.debug_log_counts, g_options.debug_check)) {
        wsmod_log("parallel_sorts: the scene's list sorts could not be hooked, nothing changed");
        return;
    }
    const HANDLE watcher = CreateThread(nullptr, 0, watch_loop, nullptr, 0, nullptr);
    if (watcher == nullptr) {
        wsmod_log("parallel_sorts: no thread for the off switch and the counts (error %lu)", GetLastError());
    }
    else {
        CloseHandle(watcher);
    }
    wsmod_log("parallel_sorts: the scene's two lists are sorted without the game's jobs%s%s%s",
              off ? "; off for now (wsmod\\parallel_sorts_off is there)" : "",
              g_options.debug_log_counts ? "; the counts are logged every 10 s" : "",
              g_options.debug_check ? "; each sort's order is checked" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_parallel_sorts_feature = {
        .name = "parallel_sorts",
        .enabled_by_default = true,
        .description = WSMOD_PARALLEL_SORTS_DESCRIPTION,
        .default_settings = nullptr,
        .diagnostics_settings = WSMOD_PARALLEL_SORTS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_SORTS_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
