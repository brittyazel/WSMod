// job_workers.c - the job system's worker count
//
// Hooks kernel32!GetSystemInfo. When it is called from the one place where the job system sizes its pool of
// worker threads (FUN_1401c80a0, build 16042), the processor count it reports is lowered to the configured
// number; every other caller gets the real answer. The call site's bytes are checked first, so a different build
// of the game is left alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_workers.h"

#include "level_dispatch.h"
#include "options.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
static const void* g_job_system_return; // the return address of the job system's call
static uint32_t g_setting; // the `workers` setting
static uint32_t g_physical_cores; // 0 if they could not be counted

/// Replacement for kernel32!GetSystemInfo. Every caller gets the real answer, except the job system, which gets
/// a smaller processor count.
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
    const uint32_t workers = wsmod_job_workers_count(g_setting, game_count, g_physical_cores);
    wsmod_log("job_workers: the job system starts %u worker threads instead of %u (%lu logical CPUs, %u cores)",
              workers, game_count, info->dwNumberOfProcessors, g_physical_cores);
    info->dwNumberOfProcessors = workers;
}

/// Counts the machine's physical cores (each core once, however many threads it runs).
///
/// @return The number of cores, or 0 if Windows cannot tell.
static uint32_t count_physical_cores() {
    DWORD size = 0;
    if (GetLogicalProcessorInformation(nullptr, &size) || GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return 0;
    }
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION* entries = malloc(size);
    if (!entries) {
        return 0;
    }
    uint32_t cores = 0;
    if (GetLogicalProcessorInformation(entries, &size)) {
        const size_t count = size / sizeof entries[0];
        for (size_t i = 0; i < count; i++) {
            if (entries[i].Relationship == RelationProcessorCore) {
                cores++;
            }
        }
    }
    free(entries);
    return cores;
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

    // the object update's levels: independent of the worker count, so done first
    if (wsmod_level_dispatch_install(options.debug_log_levels)) {
        wsmod_log("job_workers: object update: the main thread helps the workers, groups of up to 16 objects stay "
            "on it");
    }

    const uint8_t* call_site = wsmod_game_image_rva_to_ptr(CALL_RVA, sizeof CALL_BYTES);
    if (!call_site || memcmp(call_site, CALL_BYTES, sizeof CALL_BYTES) != 0) {
        wsmod_log("job_workers: the job system's code is not the build this knows, nothing changed");
        return;
    }
    g_job_system_return = call_site + (RETURN_RVA - CALL_RVA);
    g_setting = options.workers;
    g_physical_cores = count_physical_cores();
    if (!wsmod_hook_install_api(L"kernel32.dll", "GetSystemInfo", (void*)get_system_info_detour,
                                (void**)&g_real_get_system_info)) {
        wsmod_log("job_workers: hook failed, the game starts its usual worker threads");
        return;
    }
    if (options.workers == 0) {
        wsmod_log("job_workers: the job system will get a worker thread for every two cores (%u cores)",
                  g_physical_cores);
    }
    else {
        wsmod_log("job_workers: the job system will get at most %u worker threads", options.workers);
    }
}

const WSModFeature wsmod_job_workers_feature = {
        .name = "job_workers",
        .enabled_by_default = true,
        .description = WSMOD_JOB_WORKERS_DESCRIPTION,
        .default_settings = WSMOD_JOB_WORKERS_DEFAULT_SETTINGS,
        .keys = WSMOD_JOB_WORKERS_KEYS,
        .apply = apply,
    };
