// options.c - reading the [ssao] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SSAO_KEYS[] = {
        "strength", "direct_light_percent", "detail_strength", "half_resolution",
        "debug_show_ao", "debug_log_cost", "debug_ao_trace",
        nullptr
    };

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_ssao_options_read(const WSModIniSection* section, WSModSsaoOptions* out, char* err,
                             const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->strength = WSMOD_SSAO_DEFAULT_STRENGTH;
    out->direct_light_percent = WSMOD_SSAO_DEFAULT_DIRECT_LIGHT_PERCENT;
    out->detail_strength = WSMOD_SSAO_DEFAULT_DETAIL_STRENGTH;
    return wsmod_ini_section_uint(section, "strength", WSMOD_SSAO_MIN_STRENGTH, WSMOD_SSAO_MAX_STRENGTH,
                                  &out->strength, err, err_size) &&
        wsmod_ini_section_uint(section, "direct_light_percent", 0, WSMOD_SSAO_MAX_DIRECT_LIGHT_PERCENT,
                               &out->direct_light_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "detail_strength", WSMOD_SSAO_MIN_STRENGTH, WSMOD_SSAO_MAX_STRENGTH,
                               &out->detail_strength, err, err_size) &&
        wsmod_ini_section_flag(section, "half_resolution", &out->half_resolution, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_show_ao", &out->debug_show_ao, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_ao_trace", &out->debug_ao_trace, err, err_size);
}
