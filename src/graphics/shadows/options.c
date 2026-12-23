// options.c - reading the [shadows] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SHADOWS_KEYS[] = {
        "shadow_distance_m", "shadow_darkness_percent", "debug_log_cost", nullptr
    };

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_shadows_options_read(const WSModIniSection* section, WSModShadowsOptions* out, char* err,
                                const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->shadow_distance_m = WSMOD_SHADOWS_DEFAULT_DISTANCE_M;
    out->shadow_darkness_percent = WSMOD_SHADOWS_DEFAULT_DARKNESS_PERCENT;
    return wsmod_ini_section_uint(section, "shadow_distance_m", WSMOD_SHADOWS_MIN_DISTANCE_M,
                                  WSMOD_SHADOWS_MAX_DISTANCE_M, &out->shadow_distance_m, err, err_size) &&
        wsmod_ini_section_uint(section, "shadow_darkness_percent", 0, WSMOD_SHADOWS_MAX_DARKNESS_PERCENT,
                               &out->shadow_darkness_percent, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}
