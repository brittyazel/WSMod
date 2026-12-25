// options.c - reading the [lighting] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdio.h>
#include <string.h>

const char* const WSMOD_LIGHTING_KEYS[] = {"debug_show_clipped", "debug_log_clipped", "debug_tune", nullptr};

/// The keys of the file debug_tune reads.
static const char* const TUNE_KEYS[] = {
        "sun_from_sky_percent", "moon_saturation_percent", "sky_percent", "sky_night_percent",
        "sky_brightness_percent", "sky_haze_percent",
        "keep_hue_percent", "sun_shine_percent", "room_to_shade_percent",
        "room_glow_start_percent", "ground_most_percent",
        "lamp_most_percent", "lamp_least_percent", "lamp_reach_percent", "highlight_start_percent",
        "bloom_limit_percent", nullptr
    };

/// The longest text debug_tune reads, with its header, in bytes.
static constexpr size_t MAX_TUNE_TEXT = 2048;

// brighter than any 16-bit float: no limit
static constexpr float NO_LIMIT = 65536.0f;

/// Reads the values debug_tune's file has over what is there.
///
/// @param section   The file, as a section.
/// @param out       The values; those set are changed.
/// @param err       Receives a one-line message if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong.
static bool read_settings(const WSModIniSection* section, WSModLightingOptions* out, char* err, const size_t err_size) {
    return wsmod_ini_section_uint(section, "sun_from_sky_percent", 0, WSMOD_LIGHTING_MAX_SUN_FROM_SKY_PERCENT,
                                  &out->sun_from_sky_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "moon_saturation_percent", 0, WSMOD_LIGHTING_MAX_MOON_SATURATION_PERCENT,
                               &out->moon_saturation_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "sky_percent", WSMOD_LIGHTING_MIN_SKY_PERCENT, WSMOD_LIGHTING_MAX_SKY_PERCENT,
                               &out->sky_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "sky_night_percent", 0, WSMOD_LIGHTING_MAX_SKY_NIGHT_PERCENT,
                               &out->sky_night_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "sky_brightness_percent", WSMOD_LIGHTING_MIN_SKY_BRIGHTNESS_PERCENT,
                               WSMOD_LIGHTING_MAX_SKY_BRIGHTNESS_PERCENT, &out->sky_brightness_percent, err,
                               err_size) &&
        wsmod_ini_section_uint(section, "sky_haze_percent", 0, WSMOD_LIGHTING_MAX_SKY_HAZE_PERCENT,
                               &out->sky_haze_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "keep_hue_percent", 0, WSMOD_LIGHTING_MAX_KEEP_HUE_PERCENT,
                               &out->keep_hue_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "sun_shine_percent", 0, WSMOD_LIGHTING_MAX_SUN_SHINE_PERCENT,
                               &out->sun_shine_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "room_to_shade_percent", 0, WSMOD_LIGHTING_MAX_ROOM_TO_SHADE_PERCENT,
                               &out->room_to_shade_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "room_glow_start_percent", 0, WSMOD_LIGHTING_MAX_ROOM_GLOW_START_PERCENT,
                               &out->room_glow_start_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "ground_most_percent", 0, WSMOD_LIGHTING_MAX_GROUND_MOST_PERCENT,
                               &out->ground_most_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "lamp_most_percent", 0, WSMOD_LIGHTING_MAX_LAMP_PERCENT,
                               &out->lamp_most_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "lamp_least_percent", 0, WSMOD_LIGHTING_MAX_LAMP_PERCENT,
                               &out->lamp_least_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "lamp_reach_percent", WSMOD_LIGHTING_MIN_LAMP_REACH_PERCENT,
                               WSMOD_LIGHTING_MAX_LAMP_REACH_PERCENT, &out->lamp_reach_percent, err, err_size) &&
        wsmod_ini_section_uint(section, "highlight_start_percent", WSMOD_LIGHTING_MIN_HIGHLIGHT_START_PERCENT,
                               WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT, &out->highlight_start_percent, err,
                               err_size) &&
        wsmod_ini_section_uint(section, "bloom_limit_percent", WSMOD_LIGHTING_MIN_BLOOM_LIMIT_PERCENT,
                               WSMOD_LIGHTING_MAX_BLOOM_LIMIT_PERCENT, &out->bloom_limit_percent, err, err_size);
}

/// The light's values are fixed; only the debugging keys are read, stopping at the first bad one.
bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                 const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->sun_from_sky_percent = WSMOD_LIGHTING_DEFAULT_SUN_FROM_SKY_PERCENT;
    out->moon_saturation_percent = WSMOD_LIGHTING_DEFAULT_MOON_SATURATION_PERCENT;
    out->sky_percent = WSMOD_LIGHTING_DEFAULT_SKY_PERCENT;
    out->sky_night_percent = WSMOD_LIGHTING_DEFAULT_SKY_NIGHT_PERCENT;
    out->sky_brightness_percent = WSMOD_LIGHTING_DEFAULT_SKY_BRIGHTNESS_PERCENT;
    out->sky_haze_percent = WSMOD_LIGHTING_DEFAULT_SKY_HAZE_PERCENT;
    out->keep_hue_percent = WSMOD_LIGHTING_DEFAULT_KEEP_HUE_PERCENT;
    out->sun_shine_percent = WSMOD_LIGHTING_DEFAULT_SUN_SHINE_PERCENT;
    out->room_to_shade_percent = WSMOD_LIGHTING_DEFAULT_ROOM_TO_SHADE_PERCENT;
    out->room_glow_start_percent = WSMOD_LIGHTING_DEFAULT_ROOM_GLOW_START_PERCENT;
    out->ground_most_percent = WSMOD_LIGHTING_DEFAULT_GROUND_MOST_PERCENT;
    out->lamp_most_percent = WSMOD_LIGHTING_DEFAULT_LAMP_MOST_PERCENT;
    out->lamp_least_percent = WSMOD_LIGHTING_DEFAULT_LAMP_LEAST_PERCENT;
    out->lamp_reach_percent = WSMOD_LIGHTING_DEFAULT_LAMP_REACH_PERCENT;
    out->highlight_start_percent = WSMOD_LIGHTING_DEFAULT_HIGHLIGHT_START_PERCENT;
    out->bloom_limit_percent = WSMOD_LIGHTING_DEFAULT_BLOOM_LIMIT_PERCENT;
    return wsmod_ini_section_flag(section, "debug_show_clipped", &out->debug_show_clipped, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_clipped", &out->debug_log_clipped, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_tune", &out->debug_tune, err, err_size);
}

/// Puts the section's header before the text and reads it as settings.ini is. A key it does not know is a mistake, as
/// it would otherwise look like a setting that does nothing.
bool wsmod_lighting_options_tune(const char* text, WSModLightingOptions* options, char* err, const size_t err_size) {
    char with_header[MAX_TUNE_TEXT];
    const int length = snprintf(with_header, sizeof with_header, "[lighting]\n%s", text);
    if (length < 0 || (size_t)length >= sizeof with_header) {
        snprintf(err, err_size, "too long");
        return false;
    }
    static WSModIni ini; // 4 KB: not for the game's stack
    if (!wsmod_ini_parse(with_header, &ini, err, err_size)) {
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = "lighting"};
    WSModLightingOptions read = *options;
    unsigned line = 0;
    const char* unknown = wsmod_ini_section_unknown_key(&section, TUNE_KEYS, &line);
    if (unknown) {
        snprintf(err, err_size, "line %u: no setting %s", line, unknown);
    }
    const bool good = !unknown && read_settings(&section, &read, err, err_size);
    if (good) {
        *options = read;
    }
    wsmod_ini_free(&ini);
    return good;
}

/// Percentages become shares.
WSModLightBalance wsmod_lighting_balance(const WSModLightingOptions* options) {
    const WSModLightBalance balance = {
            .sun_from_sky = (float)options->sun_from_sky_percent / 100.0f, .sky = (float)options->sky_percent / 100.0f,
            .sky_night = (float)options->sky_night_percent / 100.0f,
            .moon_saturation = (float)options->moon_saturation_percent / 100.0f,
            .sky_haze = (float)options->sky_haze_percent / 100.0f,
            .sun_shine = (float)options->sun_shine_percent / 100.0f,
            .room_to_shade = (float)options->room_to_shade_percent / 100.0f,
            .ground_most = (float)options->ground_most_percent / 100.0f,
            .lamp_most = (float)options->lamp_most_percent / 100.0f,
            .lamp_least = (float)options->lamp_least_percent / 100.0f,
            .lamp_reach = (float)options->lamp_reach_percent / 100.0f,
        };
    return balance;
}

/// Percentages become shares of white. A start of 100 becomes one no colour reaches: the curve has no room at 1.
WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, const bool original,
                                                const float day) {
    WSModLightingConstants constants = {
            .highlight_start = NO_LIMIT, .light_limit = 1.0f, .bloom_limit = 1.0f, .sky_brightness = 1.0f,
        };
    if (original) {
        return constants;
    }
    if (options->highlight_start_percent < WSMOD_LIGHTING_MAX_HIGHLIGHT_START_PERCENT) {
        constants.highlight_start = (float)options->highlight_start_percent / 100.0f;
    }
    constants.light_limit = NO_LIMIT;
    constants.bloom_limit = (float)options->bloom_limit_percent / 100.0f;
    const float by_day = (float)options->sky_brightness_percent / 100.0f;
    constants.sky_brightness = by_day * day + (1.0f - day);
    constants.keep_hue = (float)options->keep_hue_percent / 100.0f;
    return constants;
}
