// options.c - reading the [lighting] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include "../../platform/game/picture_light.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const char* const WSMOD_LIGHTING_KEYS[] = {"hdr", "hdr_paper_white_nits", "hdr_peak_nits", "debug_tune", nullptr};

/// One of the values the light's look is made of: its key in the file debug_tune reads, its field, the least and the
/// most it can be, and what it is.
typedef struct {
    const char* key;
    size_t field;
    uint32_t least;
    uint32_t most;
    uint32_t chosen;
} LookValue;

#define FIELD(name) #name, offsetof(WSModLightingOptions, name)
static const LookValue LOOK[] = {
        {FIELD(sun_from_sky_percent), 0, 100, 50},
        {FIELD(night_dark_percent), 0, 100, 100},
        {FIELD(sky_brightness_percent), 50, 100, 85},
        {FIELD(sky_haze_percent), 0, 100, 30},
        {FIELD(keep_hue_percent), 0, 100, 20},
        {FIELD(sun_shine_percent), 0, 2000, 400},
        {FIELD(room_to_shade_percent), 0, 100, 50},
        {FIELD(room_glow_start_percent), 0, 400, 100},
        {FIELD(ground_most_percent), 0, 400, 100},
        {FIELD(lamp_most_percent), 0, 400, 125},
        {FIELD(lamp_least_percent), 0, 400, 25},
        {FIELD(lamp_reach_percent), 100, 200, 115},
        {FIELD(bloom_limit_percent), 100, 400, 200},
        {FIELD(halo_percent), 100, 400, 200},
        {FIELD(hdr_paper_white_nits), 0, 1000, 0},
        {FIELD(hdr_peak_nits), 0, 10000, 0},
        {FIELD(hdr_expand_percent), 100, 500, 160},
        {FIELD(hdr_expand_from_percent), 0, 95, 60},
        {FIELD(hdr_glow_percent), 100, 1000, 250},
    };
#undef FIELD
static constexpr size_t LOOK_VALUES = sizeof LOOK / sizeof LOOK[0];
static_assert(LOOK_VALUES * sizeof(uint32_t) == offsetof(WSModLightingOptions, hdr), "each value has its row");

/// The longest text debug_tune reads, with its header, in bytes.
static constexpr size_t MAX_TUNE_TEXT = 2048;

// brighter than any 16-bit float: no limit
static constexpr float NO_LIMIT = 65536.0f;

/// How much of the way from white to the brightest the monitor has the world's white is raised in HDR, up to
/// hdr_expand_percent. The rest is the sun's: with paper white near the peak clouds came as near to it as the sun. It is
/// what 160% was where that was chosen, with white at 200 nits and the peak at 450.
static constexpr float WHITE_OF_THE_WAY = 0.48f;
/// And what glows by itself, up to hdr_glow_percent: past the brightest, as few glows are as bright as white.
static constexpr float GLOW_OF_THE_WAY = 1.25f;

/// Reads the values debug_tune's file has over what is there.
///
/// @param section   The file, as a section.
/// @param out       The values; those set are changed.
/// @param err       Receives a one-line message if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong.
static bool read_look(const WSModIniSection* section, WSModLightingOptions* out, char* err, const size_t err_size) {
    for (size_t i = 0; i < LOOK_VALUES; i++) {
        const LookValue* row = &LOOK[i];
        uint32_t value;
        memcpy(&value, (const char*)out + row->field, sizeof value);
        if (!wsmod_ini_section_uint(section, row->key, row->least, row->most, &value, err, err_size)) {
            return false;
        }
        memcpy((char*)out + row->field, &value, sizeof value);
    }
    return true;
}

/// Reads how bright something is in HDR: `auto`, which is 0 in the options, or nits.
///
/// @param section   The section.
/// @param key       The key.
/// @param least     The least a number may be.
/// @param most      And the most.
/// @param nits      Receives it; left as it was if the key is not set.
/// @param err       Receives a one-line message if the value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the value is wrong.
static bool read_nits(const WSModIniSection* section, const char* key, const uint32_t least, const uint32_t most,
                      uint32_t* nits, char* err, const size_t err_size) {
    bool automatic = *nits == 0;
    uint32_t value = *nits;
    if (!wsmod_ini_section_uint_or_auto(section, key, least, most, &automatic, &value, err, err_size)) {
        return false;
    }
    *nits = automatic ? 0 : value;
    return true;
}

/// The light's values are fixed; only HDR's keys and the debugging key are read.
bool wsmod_lighting_options_read(const WSModIniSection* section, WSModLightingOptions* out, char* err,
                                 const size_t err_size) {
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < LOOK_VALUES; i++) {
        memcpy((char*)out + LOOK[i].field, &LOOK[i].chosen, sizeof LOOK[i].chosen);
    }
    return wsmod_ini_section_flag(section, "hdr", &out->hdr, err, err_size) &&
        read_nits(section, "hdr_paper_white_nits", 80, 1000, &out->hdr_paper_white_nits, err, err_size) &&
        read_nits(section, "hdr_peak_nits", 100, 10000, &out->hdr_peak_nits, err, err_size) &&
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
    const char* keys[LOOK_VALUES + 1] = {}; // the last stays nullptr: the end
    for (size_t i = 0; i < LOOK_VALUES; i++) {
        keys[i] = LOOK[i].key;
    }
    unsigned line = 0;
    const char* unknown = wsmod_ini_section_unknown_key(&section, keys, &line);
    if (unknown) {
        snprintf(err, err_size, "line %u: no setting %s", line, unknown);
    }
    const bool good = !unknown && read_look(&section, &read, err, err_size);
    if (good) {
        *options = read;
    }
    wsmod_ini_free(&ini);
    return good;
}

/// One after the other, in the table's order.
void wsmod_lighting_options_say(const WSModLightingOptions* options, char* text, const size_t size) {
    size_t length = 0;
    for (size_t i = 0; i < LOOK_VALUES && length < size; i++) {
        uint32_t value;
        memcpy(&value, (const char*)options + LOOK[i].field, sizeof value);
        const int added = snprintf(text + length, size - length, "%s%s %u", i > 0 ? ", " : "", LOOK[i].key, value);
        length += added > 0 ? (size_t)added : 0;
    }
}

/// Percentages become shares.
WSModLightBalance wsmod_lighting_balance(const WSModLightingOptions* options) {
    const WSModLightBalance balance = {
            .sun_from_sky = (float)options->sun_from_sky_percent / 100.0f,
            .night_dark = (float)options->night_dark_percent / 100.0f,
            .sky_haze = (float)options->sky_haze_percent / 100.0f,
            .room_to_shade = (float)options->room_to_shade_percent / 100.0f,
            .ground_most = (float)options->ground_most_percent / 100.0f,
            .lamp_most = (float)options->lamp_most_percent / 100.0f,
            .lamp_least = (float)options->lamp_least_percent / 100.0f,
            .lamp_reach = (float)options->lamp_reach_percent / 100.0f,
        };
    return balance;
}

/// Percentages become shares.
WSModSkiesLook wsmod_lighting_skies(const WSModLightingOptions* options) {
    const WSModSkiesLook look = {
            .sun_shine = (float)options->sun_shine_percent / 100.0f,
            .room_glow = (float)options->room_glow_start_percent / 100.0f,
        };
    return look;
}

/// Percentages become shares of white.
WSModLightingConstants wsmod_lighting_constants(const WSModLightingOptions* options, const bool original,
                                                const float day, const float brightest) {
    WSModLightingConstants constants = {
            .light_limit = 1.0f, .bloom_limit = 1.0f, .sky_brightness = 1.0f, .glow = 1.0f, .halo = 1.0f,
        };
    if (original) {
        return constants;
    }
    constants.light_limit = NO_LIMIT;
    constants.hdr = brightest > 1.0f ? 1.0f : 0.0f;
    const float with_room = 1.0f + (brightest - 1.0f) * WHITE_OF_THE_WAY;
    constants.expand = fminf((float)options->hdr_expand_percent / 100.0f, with_room);
    constants.glow = fminf((float)options->hdr_glow_percent / 100.0f, 1.0f + (brightest - 1.0f) * GLOW_OF_THE_WAY);
    constants.expand_from = (float)options->hdr_expand_from_percent / 100.0f;
    constants.bloom_limit = (float)options->bloom_limit_percent / 100.0f;
    constants.halo = (float)options->halo_percent / 100.0f;
    const float by_day = (float)options->sky_brightness_percent / 100.0f;
    constants.sky_brightness = by_day * day + (1.0f - day);
    constants.keep_hue = (float)options->keep_hue_percent / 100.0f;
    return constants;
}

/// Its own light as the last color pass raises it, in the picture's steps, and what the bloom adds.
WSModFarGlow wsmod_lighting_far_glow(const WSModLightingOptions* options, const WSModLightingConstants* constants,
                                     const WSModSkiesGlow* glow) {
    const float raised = powf(fmaxf(constants->glow, 1.0f), 1.0f / WSMOD_PICTURE_POWER);
    const float halo = fmaxf((float)options->halo_percent / 100.0f - glow->from, 0.0f) * glow->strength;
    const WSModFarGlow far_glow = {
            .times = raised + halo, .bloom_from = glow->from, .bloom_strength = glow->strength,
        };
    return far_glow;
}
