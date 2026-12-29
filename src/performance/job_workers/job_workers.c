// job_workers.c - the job system's worker count
//
// The one place where the job system sizes its pool of worker threads (FUN_1401c80a0, build 16042) takes the logical
// CPUs, at most 32. That limit is a number in the game's code: the count wanted is written over it. The code is checked
// first, so a different build of the game is left alone. The object update's level hand-off (level_dispatch), the
// main thread's job waits (main_help), and the sorts of the land's squares (square_sorts) are installed from here too.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_workers.h"

#include "level_dispatch.h"
#include "main_help.h"
#include "options.h"
#include "square_sorts.h"
#include "work_log.h"

#include "../../core/job_system.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../platform/process.h"

#include <stddef.h>
#include <stdint.h>

/// Where the job system limits its workers, right after it has asked GetSystemInfo for the logical CPUs.
static constexpr uint32_t LIMIT_RVA = 0x1c80d7;
static constexpr uint8_t LIMIT_BYTES[] = {
        0x8b, 0x44, 0x24, 0x50, // mov eax, [rsp + 0x50]    (the logical CPUs)
        0xb9, WSMOD_JOB_SYSTEM_MAX_THREADS, 0x00, 0x00, 0x00, // mov ecx, 0x20    (the limit)
        0x3b, 0xc1, // cmp eax, ecx
        0x0f, 0x47, 0xc1, // cmova eax, ecx
    };
/// Where the limit is in it, a uint32_t.
static constexpr size_t LIMIT_OFFSET = 5;

/// Writes the worker count over the game's limit, and says it for the other features' `auto` thread counts.
///
/// @param options  The settings.
static void limit_workers(const WSModJobWorkersOptions* options) {
    uint8_t* const code = wsmod_game_image_rva_to_ptr(LIMIT_RVA, sizeof LIMIT_BYTES);
    if (!code || !wsmod_game_image_matches(LIMIT_RVA, LIMIT_BYTES, sizeof LIMIT_BYTES)) {
        wsmod_log("job_workers: the job system's code is not the build this knows; it starts its usual "
                  "worker threads");
        return;
    }
    const uint32_t logical_cpus = wsmod_process_logical_cpus();
    const uint32_t cores = wsmod_process_physical_cores();
    const uint32_t usual = wsmod_job_system_threads(false, logical_cpus, logical_cpus);
    const uint32_t workers = wsmod_job_workers_count(options, logical_cpus, cores);
    if (!wsmod_memory_write_code(code + LIMIT_OFFSET, (const uint8_t*)&workers, sizeof workers)) {
        wsmod_log("job_workers: could not write the job system's limit; it starts its usual worker threads");
        return;
    }
    wsmod_job_system_set_workers(workers);
    wsmod_log("job_workers: the job system will start %u worker threads instead of %u (%u logical CPUs, %u cores)",
              workers, usual, logical_cpus, cores);
}

/// Reads the settings, then installs the four parts; each says in the log what it did.
///
/// @param settings  The [job_workers] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModJobWorkersOptions options;
    char error[160];
    if (!wsmod_job_workers_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("job_workers: [job_workers] rejected, nothing changed (%s)", error);
        return;
    }
    if (options.debug_log_levels) {
        wsmod_work_log_start();
    }
    wsmod_level_dispatch_install();
    wsmod_main_help_install();
    wsmod_square_sorts_install();
    limit_workers(&options);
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
