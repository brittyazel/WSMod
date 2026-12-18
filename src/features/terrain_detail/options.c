// options.c - reading the [terrain_detail] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_TERRAIN_DETAIL_KEYS[] = {"debug_log_cost", "debug_show_detail", nullptr};

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_terrain_detail_options_read(const WSModIniSection* section, WSModTerrainDetailOptions* out, char* err,
                                       const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_show_detail", &out->debug_show_detail, err, err_size);
}
