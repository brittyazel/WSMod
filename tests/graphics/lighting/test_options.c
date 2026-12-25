// test_options.c - host unit tests of `lighting`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/lighting/options.h"

#include <string.h>

OPTIONS_READER(read_lighting, WSModLightingOptions, wsmod_lighting_options_read)

/// Whether debug_tune's file with one line is refused with a message that names it.
///
/// @param line    The line.
/// @param reason  What the message must contain.
/// @return True if it was.
static bool tune_rejects(const char* line, const char* reason) {
    char err[256];
    WSModLightingOptions options = {};
    return !wsmod_lighting_options_tune(line, &options, err, sizeof err) && strstr(err, reason);
}

/// Runs the checks every feature's options get, with only debugging keys, all in diagnostics.ini; those neither yes nor
/// no refused, and each read into its own field.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_LIGHTING_DEFAULT_SETTINGS WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS;
    check_options("lighting", WSMOD_LIGHTING_KEYS, texts, read_lighting, sizeof(WSModLightingOptions), false);
    check_split("lighting", WSMOD_LIGHTING_DEFAULT_SETTINGS, WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS);

    WSModLightingOptions options;
    CHECK(read_options("lighting", "", read_lighting, &options, err, sizeof err) && !options.debug_show_clipped &&
        !options.debug_log_clipped && !options.debug_tune);
    CHECK(rejects("lighting", read_lighting, "debug_show_clipped = maybe\n", "line 2: debug_show_clipped"));
    CHECK(read_options("lighting", "debug_show_clipped = yes\n", read_lighting, &options, err, sizeof err) &&
        options.debug_show_clipped && !options.debug_log_clipped && !options.debug_tune);
    CHECK(read_options("lighting", "debug_log_clipped = yes\n", read_lighting, &options, err, sizeof err) &&
        !options.debug_show_clipped && options.debug_log_clipped && !options.debug_tune);
    CHECK(read_options("lighting", "debug_tune = yes\n", read_lighting, &options, err, sizeof err) &&
        !options.debug_show_clipped && !options.debug_log_clipped && options.debug_tune);
}

/// How the light looks, which the section cannot change, not even with a value out of range.
static void test_look() {
    static const char* const sections[] = {
            "",
            "sun_from_sky_percent = 0\nsky_percent = 900\nmoon_saturation_percent = 80\nsky_haze_percent = 40\n"
            "sky_brightness_percent = 60\nlamp_most_percent = 300\nlamp_least_percent = 0\n"
            "lamp_reach_percent = 125\nhighlight_start_percent = 60\nbloom_limit_percent = 300\n",
        };
    for (size_t i = 0; i < sizeof sections / sizeof sections[0]; i++) {
        char err[256];
        WSModLightingOptions options;
        CHECK(read_options("lighting", sections[i], read_lighting, &options, err, sizeof err));
        CHECK(options.sun_from_sky_percent == 50 && options.sky_percent == 100 &&
            options.sky_night_percent == 14 &&
            options.moon_saturation_percent == 10 && options.sky_haze_percent == 30 &&
            options.sky_brightness_percent == 85 && options.room_to_shade_percent == 50 &&
            options.ground_most_percent == 100 && options.sun_shine_percent == 400 &&
            options.keep_hue_percent == 20 && options.room_glow_start_percent == 100 &&
            options.lamp_most_percent == 125 &&
            options.lamp_least_percent == 25 && options.lamp_reach_percent == 115 &&
            options.highlight_start_percent == 95 && options.bloom_limit_percent == 200);
    }
}

/// The keys of debug_tune's file: their ranges and fields, and the shares they become.
static void test_lights() {
    CHECK(tune_rejects("sun_from_sky_percent = 101\n", "sun_from_sky_percent"));
    CHECK(tune_rejects("sky_percent = 24\n", "sky_percent"));
    CHECK(tune_rejects("sky_percent = 101\n", "sky_percent"));
    CHECK(tune_rejects("room_to_shade_percent = 101\n", "room_to_shade_percent"));
    CHECK(tune_rejects("sky_night_percent = 101\n", "sky_night_percent"));
    CHECK(tune_rejects("ground_most_percent = 401\n", "ground_most_percent"));
    CHECK(tune_rejects("room_glow_start_percent = 401\n", "room_glow_start_percent"));
    CHECK(tune_rejects("lamp_most_percent = 401\n", "lamp_most_percent"));
    CHECK(tune_rejects("sky_brightness_percent = 49\n", "sky_brightness_percent"));
    CHECK(tune_rejects("moon_saturation_percent = 101\n", "moon_saturation_percent"));
    CHECK(tune_rejects("sky_haze_percent = 101\n", "sky_haze_percent"));
    CHECK(tune_rejects("lamp_least_percent = 401\n", "lamp_least_percent"));
    CHECK(tune_rejects("lamp_reach_percent = 99\n", "lamp_reach_percent"));
    CHECK(tune_rejects("lamp_reach_percent = 201\n", "lamp_reach_percent"));
    CHECK(tune_rejects("highlight_start_percent = 49\n", "highlight_start_percent"));
    CHECK(tune_rejects("highlight_start_percent = 101\n", "highlight_start_percent"));
    CHECK(tune_rejects("bloom_limit_percent = 99\n", "bloom_limit_percent"));
    CHECK(tune_rejects("bloom_limit_percent = 401\n", "bloom_limit_percent"));
    CHECK(tune_rejects("debug_show_clipped = yes\n", "debug_show_clipped"));
    static const char all[] =
        "sun_from_sky_percent = 0\nsky_percent = 50\nlamp_most_percent = 300\nlamp_least_percent = 0\n"
        "moon_saturation_percent = 80\nsky_haze_percent = 40\nsky_brightness_percent = 60\n"
        "lamp_reach_percent = 125\nhighlight_start_percent = 60\nbloom_limit_percent = 300\nroom_to_shade_percent = 40\n"
        "ground_most_percent = 110\nsun_shine_percent = 250\nkeep_hue_percent = 40\nsky_night_percent = 30\n"
        "room_glow_start_percent = 35\n";
    char err[256];
    WSModLightingOptions options = {};
    CHECK(wsmod_lighting_options_tune(all, &options, err, sizeof err) &&
        options.highlight_start_percent == 60 && options.bloom_limit_percent == 300 &&
        options.room_glow_start_percent == 35);
    const WSModLightBalance balance = wsmod_lighting_balance(&options);
    CHECK(balance.sun_from_sky == 0.0f && balance.sky == 0.5f && balance.sky_night == 0.3f &&
        balance.lamp_reach == 1.25f &&
        balance.lamp_most == 3.0f && balance.room_to_shade == 0.4f && balance.ground_most == 1.1f &&
        balance.sun_shine == 2.5f &&
        balance.lamp_least == 0.0f &&
        balance.sky_haze == 0.4f && balance.moon_saturation == 0.8f &&
        wsmod_lighting_constants(&options, false, 1.0f).sky_brightness == 0.6f &&
        wsmod_lighting_constants(&options, false, 1.0f).keep_hue == 0.4f);
}

/// debug_tune's text: what it has is changed and the rest stays; with a mistake (a value out of range, a key that does
/// not exist, no setting at all, too much of it) nothing is, and the message says what.
static void test_tune() {
    char err[256];
    WSModLightingOptions options = {.sky_percent = 80, .lamp_least_percent = 200, .debug_show_clipped = true};
    CHECK(wsmod_lighting_options_tune("sky_percent = 60\r\n", &options, err, sizeof err) &&
        options.sky_percent == 60 && options.lamp_least_percent == 200 && options.debug_show_clipped);
    CHECK(wsmod_lighting_options_tune("", &options, err, sizeof err) && options.sky_percent == 60);
    CHECK(!wsmod_lighting_options_tune("sky_percent = 70\nlamp_least_percent = 900\n", &options, err, sizeof err) &&
        options.sky_percent == 60 && strstr(err, "lamp_least_percent"));
    CHECK(!wsmod_lighting_options_tune("lamps = 300\n", &options, err, sizeof err) && strstr(err, "lamps"));
    CHECK(!wsmod_lighting_options_tune("brighter\n", &options, err, sizeof err));
    static char long_text[4096];
    memset(long_text, '#', sizeof long_text - 1);
    CHECK(!wsmod_lighting_options_tune(long_text, &options, err, sizeof err) && strstr(err, "too long"));
}

/// The shaders' constants: percentages as shares of white; a start of 100 out of any colour's reach, not 1, where the
/// curve would divide by 0; and the game's own picture cut off at white everywhere, whatever is set.
static void test_constants() {
    const WSModLightingOptions options = {.highlight_start_percent = 75, .bloom_limit_percent = 250};
    const WSModLightingConstants constants = wsmod_lighting_constants(&options, false, 1.0f);
    CHECK(constants.highlight_start == 0.75f && constants.bloom_limit == 2.5f && constants.light_limit > 65504.0f);

    const WSModLightingOptions no_roll_off = {.highlight_start_percent = 100, .bloom_limit_percent = 100};
    const WSModLightingConstants cut = wsmod_lighting_constants(&no_roll_off, false, 1.0f);
    CHECK(cut.highlight_start > 65504.0f && cut.bloom_limit == 1.0f && cut.light_limit > 65504.0f);

    const WSModLightingConstants original = wsmod_lighting_constants(&options, true, 1.0f);
    CHECK(original.highlight_start > 65504.0f && original.bloom_limit == 1.0f && original.sky_brightness == 1.0f &&
        original.light_limit == 1.0f);

    // a bright sky is dimmed by the day alone, however bright the night's is
    const WSModLightingOptions dimmed = {.sky_brightness_percent = 50};
    CHECK(wsmod_lighting_constants(&dimmed, false, 1.0f).sky_brightness == 0.5f);
    CHECK(wsmod_lighting_constants(&dimmed, false, 0.5f).sky_brightness == 0.75f);
    CHECK(wsmod_lighting_constants(&dimmed, false, 0.0f).sky_brightness == 1.0f);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_look();
    test_lights();
    test_tune();
    test_constants();
    return check_report();
}
