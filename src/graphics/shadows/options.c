// options.c - reading the [shadows] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SHADOWS_KEYS[] = {
        "map_size", "shadow_darkness_percent", "debug_log_cost", "debug_log_shadow", "debug_log_recorded", nullptr
    };

/// Starts from the defaults and reads each key that is set over them; a map_size in range but not one of the sizes
/// offered becomes 0, and is kept in map_size_ignored for the feature to log.
bool wsmod_shadows_options_read(const WSModIniSection* section, WSModShadowsOptions* out, char* err,
                                const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->map_size = WSMOD_SHADOWS_DEFAULT_MAP_SIZE;
    out->shadow_darkness_percent = WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT;
    if (!wsmod_ini_section_uint(section, "map_size", 0, WSMOD_SHADOWS_MAX_MAP_SIZE, &out->map_size, err,
                                err_size) ||
        !wsmod_ini_section_uint(section, "shadow_darkness_percent", 0, WSMOD_SHADOWS_MAX_DARKNESS_PERCENT,
                                &out->shadow_darkness_percent, err, err_size) ||
        !wsmod_ini_section_flag(section, "debug_log_shadow", &out->debug_log_shadow, err, err_size) ||
        !wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) ||
        !wsmod_ini_section_flag(section, "debug_log_recorded", &out->debug_log_recorded, err, err_size)) {
        return false;
    }
    if (out->map_size != 0 && out->map_size != 4096 && out->map_size != 8192 && out->map_size != 16384) {
        out->map_size_ignored = out->map_size;
        out->map_size = 0;
    }
    return true;
}
