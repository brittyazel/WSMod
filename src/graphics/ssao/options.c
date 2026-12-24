// options.c - reading the [ssao] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SSAO_KEYS[] = {
        "strength", "debug_show_ao", "debug_log_cost", nullptr
    };

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_ssao_options_read(const WSModIniSection* section, WSModSsaoOptions* out, char* err,
                             const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->strength = WSMOD_SSAO_DEFAULT_STRENGTH;
    return wsmod_ini_section_uint(section, "strength", WSMOD_SSAO_MIN_STRENGTH, WSMOD_SSAO_MAX_STRENGTH,
                                  &out->strength, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_show_ao", &out->debug_show_ao, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}
