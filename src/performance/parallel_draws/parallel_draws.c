// parallel_draws.c - reading the settings, checking the game's code, and installing the parts (see
// parallel_draws.h); and a crash logger for the recording threads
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
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/stack_trace.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>

/// Set once a crash has been logged, so only the first is.
static atomic_bool g_crash_logged;

/// A vectored exception handler: logs the first access violation on a recording thread, or on any thread while
/// threads record, with its stack, then lets the exception go on as it would have. (`exception` is not const: the
/// handler must match PVECTORED_EXCEPTION_HANDLER, which AddVectoredExceptionHandler takes.)
///
/// @param exception  The exception's record and the thread's registers.
/// @return EXCEPTION_CONTINUE_SEARCH always: the exception is handled as without this.
static LONG WINAPI log_crash(EXCEPTION_POINTERS* exception) {
    const EXCEPTION_RECORD* record = exception->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const int recorder = wsmod_recorders_thread_index();
    const bool recording = wsmod_game_locks_recording();
    if ((recorder < 0 && !recording) || atomic_exchange(&g_crash_logged, true)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    char where[WSMOD_MAX_PATH + 32];
    wsmod_stack_describe_address((uint64_t)(uintptr_t)record->ExceptionAddress, where, sizeof where);
    const CONTEXT* c = exception->ContextRecord;
    wsmod_log("parallel_draws: access violation at %s (%s 0x%llx) on thread %lu (%s, threads %s recording); "
              "rax %llx rbx %llx rcx %llx rdx %llx rsi %llx rdi %llx r8 %llx r9 %llx",
              where, record->NumberParameters > 0 && record->ExceptionInformation[0] ? "writing" : "reading",
              record->NumberParameters > 1 ? (unsigned long long)record->ExceptionInformation[1] : 0ull,
              GetCurrentThreadId(), recorder < 0 ? "not a recording thread" : "a recording thread",
              recording ? "were" : "were not", c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi, c->R8, c->R9);
    wsmod_stack_log_context("parallel_draws: the stack at the access violation", c);
    return EXCEPTION_CONTINUE_SEARCH;
}

/// Reads the settings, checks every part's code, then installs them: the renderer's readiness, the lock around the
/// game's lazy code (game_locks), the state flush, the render queue, and last the terrain, whose loop drives the
/// frame.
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
    const uint32_t recorders = wsmod_parallel_draws_recorders(&options, wsmod_job_system_workers(),
                                                              wsmod_process_logical_cpus());
    const uint32_t threads = recorders - 1; // the main thread is one of them
    wsmod_game_renderer_install(threads);
    if (!AddVectoredExceptionHandler(1, log_crash)) {
        wsmod_log("parallel_draws: could not watch for crashes (they would not be logged)");
    }
    if (!wsmod_game_locks_install()) {
        wsmod_log("parallel_draws: the game's lazy code cannot be locked, nothing changed");
        return;
    }
    if (!wsmod_state_maps_install(options.debug_log_cost) ||
        !wsmod_render_queue_install(options.debug_log_cost, options.debug_log_passes) ||
        !wsmod_terrain_install(options.debug_log_cost)) {
        wsmod_log("parallel_draws: hook failed, the game draws as before");
        return;
    }
    wsmod_log("parallel_draws: hooked the terrain loop and the render queue; recording starts with the first frame "
              "(%u threads besides the main one), the models' after the game has warmed up", threads);
}

const WSModFeature wsmod_parallel_draws_feature = {
        .name = "parallel_draws",
        .enabled_by_default = false,
        .description = WSMOD_PARALLEL_DRAWS_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_PARALLEL_DRAWS_KEYS,
        .apply = apply,
    };
