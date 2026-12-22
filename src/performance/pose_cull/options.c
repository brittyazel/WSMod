// options.c - reading the [pose_cull] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_POSE_CULL_KEYS[] = {
        "skip_unseen", "debug_log_cost", nullptr,
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_pose_cull_options_read(const WSModIniSection* section, WSModPoseCullOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->skip_unseen = true;
    return wsmod_ini_section_flag(section, "skip_unseen", &out->skip_unseen, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}
