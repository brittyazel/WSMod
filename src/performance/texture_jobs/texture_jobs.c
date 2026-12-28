// texture_jobs.c - starts the feature's parts (see texture_jobs.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "texture_jobs.h"

#include "job_log.h"
#include "job_pool.h"
#include "loader_jobs.h"
#include "options.h"

#include "../../core/job_system.h"
#include "../../platform/log.h"
#include "../../platform/process.h"

#include <stdint.h>

/// How many threads the pool gets: `threads` counts the main thread, as the other features' does, though it runs none
/// of this work. So one less, and at least one.
///
/// @param options  The settings.
/// @return The count.
static uint32_t pool_threads(const WSModTextureJobsOptions* options) {
    const uint32_t given = wsmod_job_system_threads(options->threads_auto, options->threads,
                                                    wsmod_process_logical_cpus());
    return given > 1 ? given - 1 : 1;
}

/// Checks everything first, then starts the pool, then puts the hooks in: a light job can be made as soon as they are.
///
/// @param settings  The [texture_jobs] section.
static void apply(const WSModIniSection* settings) {
    WSModTextureJobsOptions options;
    char error[160];
    if (!wsmod_texture_jobs_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("texture_jobs: [texture_jobs] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_loader_jobs_known()) {
        wsmod_log("texture_jobs: the game's job code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_job_pool_find()) {
        return;
    }
    const uint32_t threads = wsmod_job_pool_start(pool_threads(&options), options.debug_check);
    if (threads == 0 || !wsmod_loader_jobs_install(options.debug_log_counts)) {
        return;
    }
    if (options.debug_log_counts || options.debug_check) {
        wsmod_job_log_start(options.debug_log_counts, options.debug_check);
    }
    wsmod_log("texture_jobs: the texture loader's jobs run on %u threads of WSMod's own%s", threads,
              wsmod_loader_jobs_off() ? "; off for now (wsmod\\texture_jobs_off is there)" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_texture_jobs_feature = {
        .name = "texture_jobs",
        .enabled_by_default = true,
        .description = WSMOD_TEXTURE_JOBS_DESCRIPTION,
        .default_settings = WSMOD_TEXTURE_JOBS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_TEXTURE_JOBS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_TEXTURE_JOBS_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
