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

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults,
/// values out of range or neither yes nor no refused, and each key read into its own field.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_LIGHTING_DEFAULT_SETTINGS WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS;
    check_options("lighting", WSMOD_LIGHTING_KEYS, texts, read_lighting, sizeof(WSModLightingOptions), false);
    check_split("lighting", WSMOD_LIGHTING_DEFAULT_SETTINGS, WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS);

    WSModLightingOptions options;
    CHECK(read_options("lighting", "", read_lighting, &options, err, sizeof err) && !options.debug_show_clipped &&
        !options.debug_log_clipped && options.highlight_start_percent == 95 && options.bloom_limit_percent == 200);
    CHECK(rejects("lighting", read_lighting, "highlight_start_percent = 49\n", "line 2: highlight_start_percent"));
    CHECK(rejects("lighting", read_lighting, "highlight_start_percent = 101\n", "line 2: highlight_start_percent"));
    CHECK(rejects("lighting", read_lighting, "bloom_limit_percent = 99\n", "line 2: bloom_limit_percent"));
    CHECK(rejects("lighting", read_lighting, "bloom_limit_percent = 401\n", "line 2: bloom_limit_percent"));
    CHECK(read_options("lighting", "highlight_start_percent = 60\nbloom_limit_percent = 300\n", read_lighting,
        &options, err, sizeof err) && options.highlight_start_percent == 60 && options.bloom_limit_percent == 300);
    CHECK(rejects("lighting", read_lighting, "debug_show_clipped = maybe\n", "line 2: debug_show_clipped"));
    CHECK(read_options("lighting", "debug_show_clipped = yes\n", read_lighting, &options, err, sizeof err) &&
        options.debug_show_clipped && !options.debug_log_clipped);
    CHECK(read_options("lighting", "debug_log_clipped = yes\n", read_lighting, &options, err, sizeof err) &&
        !options.debug_show_clipped && options.debug_log_clipped);
}

/// The keys of the lights: their defaults, ranges and fields, and the shares they become.
static void test_lights() {
    char err[256];
    WSModLightingOptions options;
    CHECK(read_options("lighting", "", read_lighting, &options, err, sizeof err) && !options.debug_tune &&
        !options.fog_overhead && options.sky_brightness_percent == 85 && options.sky_haze_percent == 30 &&
        options.moon_saturation_percent == 10 &&
        options.sun_from_sky_percent == 10 && options.sky_percent == 100 && options.shade_percent == 130 &&
        options.lamp_night_percent == 125 &&
        options.lamp_day_percent == 50 && options.lamp_reach_percent == 115);
    CHECK(rejects("lighting", read_lighting, "sun_from_sky_percent = 101\n", "line 2: sun_from_sky_percent"));
    CHECK(rejects("lighting", read_lighting, "sky_percent = 24\n", "line 2: sky_percent"));
    CHECK(rejects("lighting", read_lighting, "sky_percent = 101\n", "line 2: sky_percent"));
    CHECK(rejects("lighting", read_lighting, "lamp_night_percent = 401\n", "line 2: lamp_night_percent"));
    CHECK(rejects("lighting", read_lighting, "sky_brightness_percent = 49\n",
        "line 2: sky_brightness_percent"));
    CHECK(rejects("lighting", read_lighting, "moon_saturation_percent = 101\n",
        "line 2: moon_saturation_percent"));
    CHECK(rejects("lighting", read_lighting, "shade_percent = 99\n", "line 2: shade_percent"));
    CHECK(rejects("lighting", read_lighting, "sky_haze_percent = 101\n", "line 2: sky_haze_percent"));
    CHECK(rejects("lighting", read_lighting, "lamp_day_percent = 401\n", "line 2: lamp_day_percent"));
    CHECK(rejects("lighting", read_lighting, "lamp_reach_percent = 99\n", "line 2: lamp_reach_percent"));
    CHECK(rejects("lighting", read_lighting, "lamp_reach_percent = 201\n", "line 2: lamp_reach_percent"));
    static const char all[] =
        "sun_from_sky_percent = 0\nsky_percent = 50\nlamp_night_percent = 300\nlamp_day_percent = 0\n"
        "shade_percent = 150\nmoon_saturation_percent = 80\nsky_haze_percent = 40\n"
        "sky_brightness_percent = 60\nfog_overhead = yes\n"
        "lamp_reach_percent = 125\ndebug_tune = yes\n";
    CHECK(read_options("lighting", all, read_lighting, &options, err, sizeof err) && options.debug_tune &&
        options.fog_overhead);
    const WSModLightBalance balance = wsmod_lighting_balance(&options);
    CHECK(balance.sun_from_sky == 0.0f && balance.sky == 0.5f && balance.lamp_reach == 1.25f &&
        balance.lamp_night == 3.0f && balance.lamp_day == 0.0f &&
        balance.fog_to_view && balance.sky_haze == 0.4f && balance.moon_saturation == 0.8f && balance.shade == 1.5f &&
        wsmod_lighting_constants(&options, false).sky_brightness == 0.6f);
}

/// debug_tune's text: what it has is changed and the rest stays; with a mistake (a value out of range, a key that does
/// not exist, no setting at all, too much of it) nothing is, and the message says what.
static void test_tune() {
    char err[256];
    WSModLightingOptions options = {.sky_percent = 80, .lamp_day_percent = 200, .debug_show_clipped = true};
    CHECK(wsmod_lighting_options_tune("sky_percent = 60\r\n", &options, err, sizeof err) &&
        options.sky_percent == 60 && options.lamp_day_percent == 200 && options.debug_show_clipped);
    CHECK(wsmod_lighting_options_tune("", &options, err, sizeof err) && options.sky_percent == 60);
    CHECK(!wsmod_lighting_options_tune("sky_percent = 70\nlamp_day_percent = 900\n", &options, err, sizeof err) &&
        options.sky_percent == 60 && strstr(err, "lamp_day_percent"));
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
    const WSModLightingConstants constants = wsmod_lighting_constants(&options, false);
    CHECK(constants.highlight_start == 0.75f && constants.bloom_limit == 2.5f && constants.light_limit > 65504.0f);

    const WSModLightingOptions no_roll_off = {.highlight_start_percent = 100, .bloom_limit_percent = 100};
    const WSModLightingConstants cut = wsmod_lighting_constants(&no_roll_off, false);
    CHECK(cut.highlight_start > 65504.0f && cut.bloom_limit == 1.0f && cut.light_limit > 65504.0f);

    const WSModLightingConstants original = wsmod_lighting_constants(&options, true);
    CHECK(original.highlight_start > 65504.0f && original.bloom_limit == 1.0f && original.sky_brightness == 1.0f &&
        original.light_limit == 1.0f);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_lights();
    test_tune();
    test_constants();
    return check_report();
}
