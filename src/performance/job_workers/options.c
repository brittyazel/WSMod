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
    if (!wsmod_ini_section_uint_or_auto(section, "workers", 0, WSMOD_JOB_WORKERS_MAX_WORKERS, &out->workers_auto,
                                        &out->workers, err, err_size)) {
        return false;
    }
    if (!out->workers_auto && out->workers == 0) {
        out->workers_auto = true; // 0 meant auto before auto was a word
    }
    return wsmod_ini_section_flag(section, "debug_log_levels", &out->debug_log_levels, err, err_size);
}

/// Takes the setting, or for auto half the physical cores (a quarter of the logical CPUs when the cores are unknown,
/// as most CPUs run two threads a core), at least 2; then keeps it between 1 and what the game would start.
uint32_t wsmod_job_workers_count(const WSModJobWorkersOptions* options, const uint32_t game_count,
                                 const uint32_t physical_cores) {
    uint32_t wanted = options->workers;
    if (options->workers_auto) {
        wanted = physical_cores != 0 ? physical_cores / 2 : game_count / 4;
        if (wanted < 2) {
            wanted = 2;
        }
    }
    if (wanted > game_count) {
        wanted = game_count;
    }
    return wanted != 0 ? wanted : 1;
}
