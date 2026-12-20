// options.c - reading the [job_signals] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_JOB_SIGNALS_KEYS[] = {
        "debug_log_counts", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_job_signals_options_read(const WSModIniSection* section, WSModJobSignalsOptions* out, char* err,
                                    const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size);
}
