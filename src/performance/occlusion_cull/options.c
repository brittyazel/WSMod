// options.c - reading the [occlusion_cull] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_OCCLUSION_CULL_KEYS[] = {
        "threads", "debug_log_counts", "debug_count_only", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_occlusion_cull_options_read(const WSModIniSection* section, WSModOcclusionCullOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->threads_auto = true;
    // any number: too many is capped where the count is worked out, not refused
    return wsmod_ini_section_uint_or_auto(section, "threads", 1, UINT32_MAX, &out->threads_auto, &out->threads, err,
                                          err_size) &&
        wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_count_only", &out->debug_count_only, err, err_size);
}

/// The setting, or for auto the job system's workers (the game's own count when job_workers did not set them), kept
/// between 1 and the cap.
uint32_t wsmod_occlusion_cull_threads(const WSModOcclusionCullOptions* options, const uint32_t job_workers,
                                      const uint32_t logical_cpus) {
    const uint32_t cap = logical_cpus < WSMOD_OCCLUSION_CULL_MAX_THREADS ? logical_cpus
                                                                         : WSMOD_OCCLUSION_CULL_MAX_THREADS;
    uint32_t wanted = options->threads;
    if (options->threads_auto) {
        wanted = job_workers != 0 ? job_workers : cap;
    }
    if (wanted > cap) {
        wanted = cap;
    }
    return wanted != 0 ? wanted : 1;
}
