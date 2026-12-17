// options.c - reading the [ssao] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SSAO_KEYS[] = {
        "strength", "radius_cm", "fade_distance_m", "direct_light_percent", "enable_detail_pass", "detail_strength",
        "detail_radius_cm", "detail_fade_distance_m", "half_resolution",
        "debug_show_ao", "debug_log_cost", "debug_ao_trace",
        nullptr
    };

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_ssao_options_read(const WSModIniSection* section, WSModSsaoOptions* out, char* err,
                             const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->strength = WSMOD_SSAO_DEFAULT_STRENGTH;
    out->radius_cm = WSMOD_SSAO_DEFAULT_RADIUS_CM;
    out->fade_distance_m = WSMOD_SSAO_DEFAULT_FADE_DISTANCE_M;
    out->direct_light_percent = WSMOD_SSAO_DEFAULT_DIRECT_LIGHT_PERCENT;
    out->enable_detail_pass = true;
    out->detail_strength = WSMOD_SSAO_DEFAULT_DETAIL_STRENGTH;
    out->detail_radius_cm = WSMOD_SSAO_DEFAULT_DETAIL_RADIUS_CM;
    out->detail_fade_distance_m = WSMOD_SSAO_DEFAULT_DETAIL_FADE_DISTANCE_M;
    return wsmod_ini_section_uint(section, "strength", WSMOD_SSAO_MIN_STRENGTH, WSMOD_SSAO_MAX_STRENGTH,
                                  &out->strength, err, err_size) &&
        wsmod_ini_section_uint(section, "radius_cm", WSMOD_SSAO_MIN_RADIUS_CM, WSMOD_SSAO_MAX_RADIUS_CM,
                               &out->radius_cm, err, err_size) &&
        wsmod_ini_section_uint(section, "fade_distance_m", WSMOD_SSAO_MIN_FADE_DISTANCE_M,
                               WSMOD_SSAO_MAX_FADE_DISTANCE_M, &out->fade_distance_m, err, err_size) &&
        wsmod_ini_section_uint(section, "direct_light_percent", 0, WSMOD_SSAO_MAX_DIRECT_LIGHT_PERCENT,
                               &out->direct_light_percent, err, err_size) &&
        wsmod_ini_section_flag(section, "enable_detail_pass", &out->enable_detail_pass, err, err_size) &&
        wsmod_ini_section_uint(section, "detail_strength", WSMOD_SSAO_MIN_STRENGTH, WSMOD_SSAO_MAX_STRENGTH,
                               &out->detail_strength, err, err_size) &&
        wsmod_ini_section_uint(section, "detail_radius_cm", WSMOD_SSAO_MIN_RADIUS_CM,
                               WSMOD_SSAO_MAX_DETAIL_RADIUS_CM, &out->detail_radius_cm, err, err_size) &&
        wsmod_ini_section_uint(section, "detail_fade_distance_m", WSMOD_SSAO_MIN_FADE_DISTANCE_M,
                               WSMOD_SSAO_MAX_DETAIL_FADE_DISTANCE_M, &out->detail_fade_distance_m, err, err_size) &&
        wsmod_ini_section_flag(section, "half_resolution", &out->half_resolution, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_show_ao", &out->debug_show_ao, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_ao_trace", &out->debug_ao_trace, err, err_size);
}
