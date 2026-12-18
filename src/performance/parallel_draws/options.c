// options.c - reading the [parallel_draws] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_PARALLEL_DRAWS_KEYS[] = {
        "threads", "debug_log_cost", "debug_log_passes", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_parallel_draws_options_read(const WSModIniSection* section, WSModParallelDrawsOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->threads_auto = true;
    return wsmod_ini_section_uint_or_auto(section, "threads", 0, WSMOD_PARALLEL_DRAWS_MAX_THREADS,
                                          &out->threads_auto, &out->threads, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_passes", &out->debug_log_passes, err, err_size);
}

/// The setting, or for auto the same count job_workers gives the game's job system.
uint32_t wsmod_parallel_draws_threads(const WSModParallelDrawsOptions* options, const uint32_t physical_cores,
                                      const uint32_t logical_cpus) {
    uint32_t threads = options->threads;
    if (options->threads_auto) {
        threads = physical_cores != 0 ? physical_cores / 2 : logical_cpus / 4;
        if (threads < 2) {
            threads = 2;
        }
    }
    return threads < WSMOD_PARALLEL_DRAWS_MAX_THREADS ? threads : WSMOD_PARALLEL_DRAWS_MAX_THREADS;
}
