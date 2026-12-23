// options.c - reading the [lighting] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_LIGHTING_KEYS[] = {
        "highlight_start_percent", "bloom_limit_percent", "debug_show_clipped", "debug_log_clipped", nullptr
    };

// brighter than any 16-bit float: no limit
static constexpr float NO_LIMIT = 65536.0f;

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                 const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->highlight_start_percent = WSMOD_LIGHTING_DEFAULT_HIGHLIGHT_START_PERCENT;
    out->bloom_limit_percent = WSMOD_LIGHTING_DEFAULT_BLOOM_LIMIT_PERCENT;
    return wsmod_ini_section_uint(section, "highlight_start_percent", WSMOD_LIGHTING_MIN_HIGHLIGHT_START_PERCENT,
                                  WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT, &out->highlight_start_percent, err,
                                  err_size) &&
        wsmod_ini_section_uint(section, "bloom_limit_percent", WSMOD_LIGHTING_MIN_BLOOM_LIMIT_PERCENT,
                               WSMOD_LIGHTING_MAX_BLOOM_LIMIT_PERCENT, &out->bloom_limit_percent, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_show_clipped", &out->debug_show_clipped, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_clipped", &out->debug_log_clipped, err, err_size);
}

/// Percentages become shares of white. A start of 100 becomes one no colour reaches: the curve has no room at 1.
WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, const bool original) {
    WSModLightingConstants constants = {.highlight_start = NO_LIMIT, .light_limit = 1.0f, .bloom_limit = 1.0f};
    if (original) {
        return constants;
    }
    if (options->highlight_start_percent < WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT) {
        constants.highlight_start = (float)options->highlight_start_percent / 100.0f;
    }
    constants.light_limit = NO_LIMIT;
    constants.bloom_limit = (float)options->bloom_limit_percent / 100.0f;
    return constants;
}
