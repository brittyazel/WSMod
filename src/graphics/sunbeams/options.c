// options.c - reading the [sunbeams] section and debug_tune's file (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdio.h>
#include <string.h>

const char* const WSMOD_SUNBEAMS_KEYS[] = {"debug_tune", "debug_log_cost", nullptr};

/// The keys of debug_tune's file.
static const char* const LOOK_KEYS[] = {
        "strength_percent", "reach_m", "haze_percent", "none_below_m", "full_above_m", "show_only",
        nullptr
    };

/// The look when nothing changes it.
static const WSModSunbeamsLook FIXED_LOOK = {
        .strength_percent = 100, .reach_m = 140, .haze_percent = 15, .none_below_m = 6,
        .full_above_m = 26,
    };

/// The longest text of debug_tune's file, with the section's header.
static constexpr size_t MAX_TEXT = 1100;

/// Starts from the defaults and reads each key that is set over them, stopping at the first bad value.
bool wsmod_sunbeams_options_read(const WSModIniSection* section, WSModSunbeamsOptions* out, char* err,
                                 const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->look = FIXED_LOOK;
    return wsmod_ini_section_flag(section, "debug_tune", &out->debug_tune, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}

/// Puts a section's header before the text and reads it as settings.ini is.
bool wsmod_sunbeams_look_read(const char* text, WSModSunbeamsLook* look, char* err, const size_t err_size) {
    char with_header[MAX_TEXT];
    const int length = snprintf(with_header, sizeof with_header, "[sunbeams]\n%s", text);
    if (length < 0 || (size_t)length >= sizeof with_header) {
        snprintf(err, err_size, "too long");
        return false;
    }
    static WSModIni ini; // 4 KB: not for the game's stack
    if (!wsmod_ini_parse(with_header, &ini, err, err_size)) {
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = "sunbeams"};
    WSModSunbeamsLook read = FIXED_LOOK;
    unsigned line = 0;
    const char* unknown = wsmod_ini_section_unknown_key(&section, LOOK_KEYS, &line);
    if (unknown) {
        snprintf(err, err_size, "line %u: no setting %s", line, unknown);
    }
    const bool good = !unknown &&
        wsmod_ini_section_uint(&section, "strength_percent", 0, 1000, &read.strength_percent, err, err_size) &&
        wsmod_ini_section_uint(&section, "reach_m", 10, 200, &read.reach_m, err, err_size) &&
        wsmod_ini_section_uint(&section, "haze_percent", 0, 100, &read.haze_percent, err, err_size) &&
        wsmod_ini_section_uint(&section, "none_below_m", 0, 200, &read.none_below_m, err, err_size) &&
        wsmod_ini_section_uint(&section, "full_above_m", 1, 300, &read.full_above_m, err, err_size) &&
        wsmod_ini_section_flag(&section, "show_only", &read.show_only, err, err_size);
    const bool rises = read.none_below_m < read.full_above_m;
    if (good && !rises) {
        snprintf(err, err_size, "none_below_m must be less than full_above_m");
    }
    if (good && rises) {
        *look = read;
    }
    wsmod_ini_free(&ini);
    return good && rises;
}
