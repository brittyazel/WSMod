// options.c - reading the [occlusion_cull] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_OCCLUSION_CULL_KEYS[] = {
        "hide_characters", "debug_log_counts", "debug_count_only", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_occlusion_cull_options_read(const WSModIniSection* section, WSModOcclusionCullOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->hide_characters = true;
    return wsmod_ini_section_flag(section, "hide_characters", &out->hide_characters, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_counts", &out->debug_log_counts, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_count_only", &out->debug_count_only, err, err_size);
}
