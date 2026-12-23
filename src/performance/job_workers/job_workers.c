// job_workers.c - the job system's worker count
//
// Hooks kernel32!GetSystemInfo. When it is called from the one place where the job system sizes its pool of
// worker threads (FUN_1401c80a0, build 16042), the processor count it reports is lowered to the configured
// number; every other caller gets the real answer. The call site's bytes are checked first, so a different build
// of the game is left alone. Then it installs the object update's level hand-off (level_dispatch) and the main
// thread's job waits (main_help).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_workers.h"

#include "level_dispatch.h"
#include "main_help.h"
#include "options.h"

#include "../../core/job_system.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"

#include <windows.h>

#include <stdint.h>

/// Where the job system calls GetSystemInfo: `call [rip + GetSystemInfo]`, then the lines that read
/// dwNumberOfProcessors and cap it at 32 (`mov eax, [rsp + 0x50]`, `mov ecx, 0x20`).
static constexpr uint32_t CALL_RVA = 0x1c80d1;
static constexpr uint8_t CALL_BYTES[] = {
        0xff, 0x15, 0xb1, 0x12, 0x79, 0x00, // call qword ptr [rip + 0x7912b1]
        0x8b, 0x44, 0x24, 0x50, // mov eax, dword ptr [rsp + 0x50]
        0xb9, 0x20, 0x00, 0x00, 0x00, // mov ecx, 0x20
    };
/// The call's return address: the byte after the 6-byte call.
static constexpr uint32_t RETURN_RVA = CALL_RVA + 6;

/// kernel32!GetSystemInfo: fills in facts about the machine, among them how many logical processors it has.
typedef void WINAPI SystemInfo(LPSYSTEM_INFO info);

// declared through the type, so the compiler checks that the detour matches the function it replaces
static SystemInfo get_system_info_detour;

static SystemInfo* g_real_get_system_info;
static const void* g_job_system_return; ///< The return address of the job system's call.
static WSModJobWorkersOptions g_options; ///< The settings.
static uint32_t g_physical_cores; ///< 0 if they could not be counted.

/// Replacement for kernel32!GetSystemInfo. Every caller gets the real answer, except the job system's call, whose
/// processor count is replaced by wsmod_job_workers_count's (never more than the game would have started).
///
/// @param info  Receives the facts about the machine.
static void WINAPI get_system_info_detour(const LPSYSTEM_INFO info) {
    g_real_get_system_info(info);
    if (__builtin_return_address(0) != g_job_system_return) {
        return;
    }
    const uint32_t game_count = info->dwNumberOfProcessors < WSMOD_JOB_WORKERS_MAX_WORKERS
                                    ? info->dwNumberOfProcessors
                                    : WSMOD_JOB_WORKERS_MAX_WORKERS;
    const uint32_t workers = wsmod_job_workers_count(&g_options, game_count, g_physical_cores);
    wsmod_log("job_workers: the job system starts %u worker threads instead of %u (%lu logical CPUs, %u cores)",
              workers, game_count, info->dwNumberOfProcessors, g_physical_cores);
    info->dwNumberOfProcessors = workers;
}

/// Reads the settings, checks the call site, then hooks GetSystemInfo.
///
/// @param settings  The [job_workers] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModJobWorkersOptions options;
    char error[160];
    if (!wsmod_job_workers_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("job_workers: [job_workers] rejected, nothing changed (%s)", error);
        return;
    }

    // the object update's levels: independent of the worker count, so done first (it logs what it did)
    (void)wsmod_level_dispatch_install(options.debug_log_levels);
    // the main thread's job waits: it runs a queued job it waits for (it logs what it did)
    (void)wsmod_main_help_install(options.debug_log_levels);

    const uint8_t* call_site = wsmod_game_image_rva_to_ptr(CALL_RVA, sizeof CALL_BYTES);
    if (!wsmod_game_image_matches(CALL_RVA, CALL_BYTES, sizeof CALL_BYTES)) {
        wsmod_log("job_workers: the job system's code is not the build this knows; it starts its usual "
                  "worker threads");
        return;
    }
    g_job_system_return = call_site + (RETURN_RVA - CALL_RVA);
    g_options = options;
    g_physical_cores = wsmod_process_physical_cores();
    if (!wsmod_hook_install_api(L"kernel32.dll", "GetSystemInfo", (void*)get_system_info_detour,
                                (void**)&g_real_get_system_info)) {
        wsmod_log("job_workers: hook failed, the game starts its usual worker threads");
        return;
    }
    // what the job system will get, for the other features' `auto` thread counts (applied after this one)
    const uint32_t logical_cpus = wsmod_process_logical_cpus();
    const uint32_t game_count = logical_cpus < WSMOD_JOB_WORKERS_MAX_WORKERS
                                    ? logical_cpus
                                    : WSMOD_JOB_WORKERS_MAX_WORKERS;
    wsmod_job_system_set_workers(wsmod_job_workers_count(&options, game_count, g_physical_cores));
    if (options.workers_auto) {
        wsmod_log("job_workers: the job system will get a worker thread for every core (%u cores)",
                  g_physical_cores);
    }
    else {
        wsmod_log("job_workers: the job system will get %u worker threads (asked for %u, at most one per logical CPU)",
                  wsmod_job_system_workers(), options.workers);
    }
}

const WSModFeature wsmod_job_workers_feature = {
        .name = "job_workers",
        .enabled_by_default = true,
        .description = WSMOD_JOB_WORKERS_DESCRIPTION,
        .default_settings = WSMOD_JOB_WORKERS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_JOB_WORKERS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_JOB_WORKERS_KEYS,
        .apply = apply,
    };
