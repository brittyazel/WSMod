// options.c - reading the [weather] section and debug_tune's file (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

const char* const WSMOD_WEATHER_KEYS[] = {"debug_tune", "debug_log_cost", nullptr};

/// A number of the look, as debug_tune's file has it: a whole one, in parts of the unit the look is in.
typedef struct {
    const char* key;
    size_t offset; ///< Where in the look it goes.
    float unit; ///< How much 1 in the file is.
    uint32_t fixed; ///< What it is when nothing changes it.
    uint32_t least;
    uint32_t most;
} Number;

static const Number NUMBERS[] = {
        {"drops", offsetof(WSModRainLook, drops), 1.0f, 80000, 0, 200000},
        {"opacity_percent", offsetof(WSModRainLook, opacity), 0.01f, 35, 0, 100},
        {"width_mm", offsetof(WSModRainLook, width_m), 0.001f, 6, 1, 100},
        {"length_cm", offsetof(WSModRainLook, length_m), 0.01f, 80, 1, 500},
        {"speed_dm", offsetof(WSModRainLook, speed), 0.1f, 130, 1, 500},
        {"slant_percent", offsetof(WSModRainLook, slant), 0.01f, 14, 0, 100},
        {"near_dm", offsetof(WSModRainLook, near_m), 0.1f, 15, 1, 200},
        {"light_percent", offsetof(WSModRainLook, light), 0.01f, 100, 0, 1000},
        {"splashes", offsetof(WSModRainLook, splashes), 1.0f, 2500, 0, 20000},
        {"splash_mm", offsetof(WSModRainLook, splash_m), 0.001f, 60, 1, 1000},
        {"splash_percent", offsetof(WSModRainLook, splash_opacity), 0.01f, 65, 0, 100},
    };
static constexpr size_t NUMBER_COUNT = sizeof NUMBERS / sizeof NUMBERS[0];

/// The longest text of debug_tune's file, with the section's header.
static constexpr size_t MAX_TEXT = 1100;

/// Reads the look's numbers.
///
/// @param section   A section that has some of them; the others are as fixed.
/// @param look      Receives the look.
/// @param err       Receives a message if one is wrong.
/// @param err_size  Its size.
/// @return False if one is.
static bool read_numbers(const WSModIniSection* section, WSModRainLook* look, char* err, const size_t err_size) {
    for (size_t i = 0; i < NUMBER_COUNT; i++) {
        const Number* number = &NUMBERS[i];
        uint32_t value = number->fixed;
        if (!wsmod_ini_section_uint(section, number->key, number->least, number->most, &value, err, err_size)) {
            return false;
        }
        const float in_units = (float)value * number->unit;
        memcpy((char*)look + number->offset, &in_units, sizeof in_units);
    }
    return true;
}

/// The look is that of an empty file.
bool wsmod_weather_options_read(const WSModIniSection* section, WSModWeatherOptions* out, char* err,
                                const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_weather_look_read("", &out->look, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_tune", &out->debug_tune, err, err_size) &&
        wsmod_ini_section_flag(section, "debug_log_cost", &out->debug_log_cost, err, err_size);
}

/// Puts a section's header before the text and reads it as settings.ini is.
bool wsmod_weather_look_read(const char* text, WSModRainLook* look, char* err, const size_t err_size) {
    char with_header[MAX_TEXT];
    const int length = snprintf(with_header, sizeof with_header, "[weather]\n%s", text);
    if (length < 0 || (size_t)length >= sizeof with_header) {
        snprintf(err, err_size, "too long");
        return false;
    }
    static WSModIni ini; // 4 KB: not for the game's stack
    if (!wsmod_ini_parse(with_header, &ini, err, err_size)) {
        return false;
    }
    const WSModIniSection section = {.ini = &ini, .name = "weather"};
    const char* keys[NUMBER_COUNT + 1];
    for (size_t i = 0; i < NUMBER_COUNT; i++) {
        keys[i] = NUMBERS[i].key;
    }
    keys[NUMBER_COUNT] = nullptr;
    unsigned line = 0;
    const char* unknown = wsmod_ini_section_unknown_key(&section, keys, &line);
    if (unknown) {
        snprintf(err, err_size, "line %u: no setting %s", line, unknown);
    }
    WSModRainLook read;
    const bool good = !unknown && read_numbers(&section, &read, err, err_size);
    if (good) {
        *look = read;
    }
    wsmod_ini_free(&ini);
    return good;
}
