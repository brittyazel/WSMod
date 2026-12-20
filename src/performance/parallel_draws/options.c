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
    // any number: too many is capped where the count is worked out, not refused
    return wsmod_ini_section_uint_or_auto(section, "threads", 1, UINT32_MAX, &out->threads_auto, &out->threads, err,
                                          err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_passes", &out->debug_log_passes, err, err_size);
}
