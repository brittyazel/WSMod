// options.c - reading the [job_workers] section, and the worker count (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_JOB_WORKERS_KEYS[] = {
        "workers", "debug_log_levels", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_job_workers_options_read(const WSModIniSection* section, WSModJobWorkersOptions* out, char* err,
                                    const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->workers_auto = true;
    // any number from 1 (0 is refused: auto took its place); too many is capped where the count is worked out
    return wsmod_ini_section_uint_or_auto(section, "workers", 1, UINT32_MAX, &out->workers_auto, &out->workers, err,
                                          err_size) &&
        wsmod_ini_section_flag(section, "debug_log_levels", &out->debug_log_levels, err, err_size);
}

/// Takes the setting, or for auto one per physical core (half of `logical_cpus` when the cores are unknown, as most
/// CPUs run two threads a core); the limits are those of every thread count.
uint32_t wsmod_job_workers_count(const WSModJobWorkersOptions* options, const uint32_t logical_cpus,
                                 const uint32_t physical_cores) {
    uint32_t wanted = options->workers;
    if (options->workers_auto) {
        wanted = physical_cores != 0 ? physical_cores : logical_cpus / 2;
    }
    return wsmod_job_system_threads(false, wanted, logical_cpus);
}
