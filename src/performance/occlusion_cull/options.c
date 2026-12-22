// options.c - reading the [occlusion_cull] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_OCCLUSION_CULL_KEYS[] = {
        "threads", "hide_characters", "skip_unseen_shadows", "debug_log_counts", "debug_count_only", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_occlusion_cull_options_read(const WSModIniSection* section, WSModOcclusionCullOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->threads_auto = true;
    out->hide_characters = true;
    out->skip_unseen_shadows = true;
    // any number: too many is capped where the count is worked out, not refused
    return wsmod_ini_section_uint_or_auto(section, "threads", 1, UINT32_MAX, &out->threads_auto, &out->threads, err,
                                          err_size) &&
        wsmod_ini_section_flag(section, "hide_characters", &out->hide_characters, err, err_size) &&
        wsmod_ini_section_flag(section, "skip_unseen_shadows", &out->skip_unseen_shadows, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_count_only", &out->debug_count_only, err, err_size);
}
