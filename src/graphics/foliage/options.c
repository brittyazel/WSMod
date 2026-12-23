// options.c - reading the [foliage] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_FOLIAGE_KEYS[] = {"density_percent", "debug_log_squares", "debug_tune", nullptr};

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_foliage_options_read(const WSModIniSection* section, WSModFoliageOptions* out, char* err,
                                const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->density_percent = WSMOD_FOLIAGE_DEFAULT_DENSITY_PERCENT;
    return wsmod_ini_section_uint(section, "density_percent", WSMOD_FOLIAGE_MIN_DENSITY_PERCENT,
                                  WSMOD_FOLIAGE_MAX_DENSITY_PERCENT, &out->density_percent, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_squares", &out->debug_log_squares, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_tune", &out->debug_tune, err, err_size);
}
