// options.c - reading the [parallel_sorts] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_PARALLEL_SORTS_KEYS[] = {
        "debug_log_counts", "debug_check", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_parallel_sorts_options_read(const WSModIniSection* section, WSModParallelSortsOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_check", &out->debug_check, err, err_size);
}
