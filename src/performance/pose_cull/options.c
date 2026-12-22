// options.c - reading the [pose_cull] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_POSE_CULL_KEYS[] = {
        "debug_log_cost", nullptr,
    };

/// Starts from the default and reads the key over it, if it is set.
bool wsmod_pose_cull_options_read(const WSModIniSection* section, WSModPoseCullOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}
