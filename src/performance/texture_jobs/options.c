// options.c - reading the [texture_jobs] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_TEXTURE_JOBS_KEYS[] = {
        "threads", "start_loads_off_main", "debug_log_counts", "debug_check", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_texture_jobs_options_read(const WSModIniSection* section, WSModTextureJobsOptions* out, char* err,
                                     const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->threads_auto = true;
    out->start_loads_off_main = true;
    // any number: too many is capped where the count is worked out, not refused
    return wsmod_ini_section_uint_or_auto(section, "threads", 1, UINT32_MAX, &out->threads_auto, &out->threads, err,
                                          err_size) &&
        wsmod_ini_section_flag(section, "start_loads_off_main", &out->start_loads_off_main, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_check", &out->debug_check, err, err_size);
}
