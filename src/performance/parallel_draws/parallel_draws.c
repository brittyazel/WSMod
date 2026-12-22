// parallel_draws.c - reading the settings, checking the game's code, and installing the parts (see
// parallel_draws.h); and what the crash log claims for it
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_draws.h"

#include "game_locks.h"
#include "game_renderer.h"
#include "options.h"
#include "recorders.h"
#include "render_queue.h"
#include "state_maps.h"
#include "terrain.h"

#include "../../core/job_system.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/stack_trace.h"

#include <stdint.h>
#include <stdio.h>

/// Claims, for the crash log, an access violation on a recording thread, or on any thread while threads record.
///
/// @param detail       Receives which kind of thread it is and whether threads were recording.
/// @param detail_size  Size of `detail`, in bytes.
/// @return True if it is parallel_draws' to log.
static bool is_recording_crash(char* detail, const size_t detail_size) {
    const int recorder = wsmod_recorders_thread_index();
    const bool recording = wsmod_game_locks_recording();
    if (recorder < 0 && !recording) {
        return false;
    }
    snprintf(detail, detail_size, "%s, threads %s recording",
             recorder < 0 ? "not a recording thread" : "a recording thread", recording ? "were" : "were not");
    return true;
}

/// Reads the settings, checks every part's code, then sets up the renderer's readiness and installs the parts' hooks
/// as one: the lock around the game's lazy code (game_locks), the state flush, the render queue and the terrain,
/// whose loop drives the frame.
///
/// @param settings  The [parallel_draws] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModParallelDrawsOptions options;
    char error[160];
    if (!wsmod_parallel_draws_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("parallel_draws: [parallel_draws] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_renderer_known() || !wsmod_state_maps_known() || !wsmod_render_queue_known() ||
        !wsmod_terrain_known()) {
        wsmod_log("parallel_draws: the renderer's code is not the build this knows, nothing changed");
        return;
    }
    const uint32_t recorders = wsmod_job_system_threads(options.threads_auto, options.threads,
                                                        wsmod_process_logical_cpus());
    const uint32_t threads = recorders - 1; // the main thread is one of them
    wsmod_game_renderer_install(threads);
    if (!wsmod_stack_watch_access_violations("parallel_draws", is_recording_crash)) {
        wsmod_log("parallel_draws: could not watch for crashes (they would not be logged)");
    }
    WSModHookList hooks = {};
    if (!wsmod_game_locks_install(&hooks)) {
        wsmod_log("parallel_draws: the game's lazy code cannot be locked, nothing changed");
        return;
    }
    wsmod_state_maps_install(options.debug_log_cost, &hooks);
    if (!wsmod_render_queue_install(options.debug_log_cost, options.debug_log_passes, &hooks)) {
        wsmod_log("parallel_draws: the render queue's sort cannot be handled, nothing changed");
        return;
    }
    wsmod_terrain_install(options.debug_log_cost, &hooks);
    if (!wsmod_hook_list_install(&hooks, "parallel_draws")) {
        wsmod_log("parallel_draws: hook failed, the game draws as before");
        return;
    }
    if (!wsmod_render_queue_start()) {
        wsmod_log("parallel_draws: the render queue's passes cannot be drawn; only the terrain's draws are recorded");
        return;
    }
    wsmod_log("parallel_draws: hooked the terrain loop and the render queue; recording starts with the first frame "
              "(%u threads besides the main one), the models' once their draw's static data is set up", threads);
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_parallel_draws_feature = {
        .name = "parallel_draws",
        .enabled_by_default = true,
        .description = WSMOD_PARALLEL_DRAWS_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_DRAWS_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
