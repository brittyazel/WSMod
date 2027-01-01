// test_options.c - host unit tests of `lighting`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/lighting/options.h"

#include <math.h>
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

/// Runs the checks every feature's options get, with only a debugging key, in diagnostics.ini; one neither yes nor no
/// is refused.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_LIGHTING_DEFAULT_SETTINGS WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS;
    check_options("lighting", WSMOD_LIGHTING_KEYS, texts, read_lighting, sizeof(WSModLightingOptions));
    check_split("lighting", WSMOD_LIGHTING_DEFAULT_SETTINGS, WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS);

    WSModLightingOptions options;
    CHECK(read_options("lighting", "", read_lighting, &options, err, sizeof err) && !options.debug_tune);
    CHECK(rejects("lighting", read_lighting, "debug_tune = maybe\n", "line 2: debug_tune"));
    CHECK(read_options("lighting", "debug_tune = yes\n", read_lighting, &options, err, sizeof err) &&
        options.debug_tune);
}

/// How the light looks, which the section cannot change, not even with a value out of range.
static void test_look() {
    static const char* const sections[] = {
            "",
            "sun_from_sky_percent = 0\nroom_to_shade_percent = 900\nsky_haze_percent = 40\n"
            "sky_brightness_percent = 60\nlamp_most_percent = 300\nlamp_least_percent = 0\n"
            "lamp_reach_percent = 125\nkeep_hue_percent = 60\nbloom_limit_percent = 300\n",
        };
    for (size_t i = 0; i < sizeof sections / sizeof sections[0]; i++) {
        char err[256];
        WSModLightingOptions options;
        CHECK(read_options("lighting", sections[i], read_lighting, &options, err, sizeof err));
        CHECK(options.sun_from_sky_percent == 50 &&
            options.night_dark_percent == 100 && options.sky_haze_percent == 30 &&
            options.sky_brightness_percent == 85 && options.room_to_shade_percent == 50 &&
            options.ground_most_percent == 100 && options.sun_shine_percent == 400 &&
            options.keep_hue_percent == 20 && options.room_glow_start_percent == 100 &&
            options.lamp_most_percent == 125 &&
            options.lamp_least_percent == 25 && options.lamp_reach_percent == 115 &&
            options.bloom_limit_percent == 200 && options.halo_percent == 200);
    }
}

/// The keys of debug_tune's file: their ranges and fields, and the shares they become.
static void test_lights() {
    CHECK(tune_rejects("sun_from_sky_percent = 101\n", "sun_from_sky_percent"));
    CHECK(tune_rejects("room_to_shade_percent = 101\n", "room_to_shade_percent"));
    CHECK(tune_rejects("ground_most_percent = 401\n", "ground_most_percent"));
    CHECK(tune_rejects("room_glow_start_percent = 401\n", "room_glow_start_percent"));
    CHECK(tune_rejects("lamp_most_percent = 401\n", "lamp_most_percent"));
    CHECK(tune_rejects("sky_brightness_percent = 49\n", "sky_brightness_percent"));
    CHECK(tune_rejects("night_dark_percent = 101\n", "night_dark_percent"));
    CHECK(tune_rejects("sky_haze_percent = 101\n", "sky_haze_percent"));
    CHECK(tune_rejects("lamp_least_percent = 401\n", "lamp_least_percent"));
    CHECK(tune_rejects("lamp_reach_percent = 99\n", "lamp_reach_percent"));
    CHECK(tune_rejects("lamp_reach_percent = 201\n", "lamp_reach_percent"));
    CHECK(tune_rejects("keep_hue_percent = 101\n", "keep_hue_percent"));
    CHECK(tune_rejects("sun_shine_percent = 2001\n", "sun_shine_percent"));
    CHECK(tune_rejects("bloom_limit_percent = 99\n", "bloom_limit_percent"));
    CHECK(tune_rejects("bloom_limit_percent = 401\n", "bloom_limit_percent"));
    CHECK(tune_rejects("halo_percent = 99\n", "halo_percent"));
    CHECK(tune_rejects("halo_percent = 401\n", "halo_percent"));
    CHECK(tune_rejects("debug_tune = yes\n", "debug_tune"));
    static const char all[] =
        "sun_from_sky_percent = 0\nlamp_most_percent = 300\nlamp_least_percent = 0\n"
        "sky_haze_percent = 40\nsky_brightness_percent = 60\n"
        "lamp_reach_percent = 125\nbloom_limit_percent = 300\nroom_to_shade_percent = 40\n"
        "ground_most_percent = 110\nsun_shine_percent = 250\nkeep_hue_percent = 40\n"
        "room_glow_start_percent = 35\nhdr_expand_percent = 250\nhdr_expand_from_percent = 70\n";
    char err[256];
    WSModLightingOptions options = {};
    CHECK(wsmod_lighting_options_tune(all, &options, err, sizeof err) &&
        options.bloom_limit_percent == 300 && options.room_glow_start_percent == 35);
    const WSModLightBalance balance = wsmod_lighting_balance(&options);
    CHECK(balance.sun_from_sky == 0.0f && balance.lamp_reach == 1.25f &&
        balance.lamp_most == 3.0f && balance.room_to_shade == 0.4f && balance.ground_most == 1.1f &&
        balance.lamp_least == 0.0f &&
        balance.sky_haze == 0.4f &&
        wsmod_lighting_constants(&options, false, 1.0f, 1.0f).sky_brightness == 0.6f &&
        wsmod_lighting_constants(&options, false, 1.0f, 1.0f).keep_hue == 0.4f);
    const WSModSkiesLook skies = wsmod_lighting_skies(&options);
    CHECK(skies.sun_shine == 2.5f && skies.room_glow == 0.35f);
    char said[512];
    wsmod_lighting_options_say(&options, said, sizeof said);
    CHECK(strcmp(said, "sun_from_sky_percent 0, night_dark_percent 0, sky_brightness_percent 60, "
        "sky_haze_percent 40, keep_hue_percent 40, sun_shine_percent 250, room_to_shade_percent 40, "
        "room_glow_start_percent 35, ground_most_percent 110, lamp_most_percent 300, lamp_least_percent 0, "
        "lamp_reach_percent 125, bloom_limit_percent 300, halo_percent 0, hdr_paper_white_nits 0, hdr_peak_nits 0, "
        "hdr_expand_percent 250, hdr_expand_from_percent 70, hdr_glow_percent 0") == 0);
    char no_room[24];
    wsmod_lighting_options_say(&options, no_room, sizeof no_room);
    CHECK(strcmp(no_room, "sun_from_sky_percent 0,") == 0);
}

/// debug_tune's text: what it has is changed and the rest stays; with a mistake (a value out of range, a key that does
/// not exist, no setting at all, too much of it) nothing is, and the message says what.
static void test_tune() {
    char err[256];
    WSModLightingOptions options = {.sky_haze_percent = 80, .lamp_least_percent = 200, .debug_tune = true};
    CHECK(wsmod_lighting_options_tune("sky_haze_percent = 60\r\n", &options, err, sizeof err) &&
        options.sky_haze_percent == 60 && options.lamp_least_percent == 200 && options.debug_tune);
    CHECK(wsmod_lighting_options_tune("", &options, err, sizeof err) && options.sky_haze_percent == 60);
    CHECK(!wsmod_lighting_options_tune("sky_haze_percent = 70\nlamp_least_percent = 900\n",
            &options, err, sizeof err) &&
        options.sky_haze_percent == 60 && strstr(err, "lamp_least_percent"));
    CHECK(!wsmod_lighting_options_tune("lamps = 300\n", &options, err, sizeof err) && strstr(err, "lamps"));
    CHECK(!wsmod_lighting_options_tune("brighter\n", &options, err, sizeof err));
    static char long_text[4096];
    memset(long_text, '#', sizeof long_text - 1);
    CHECK(!wsmod_lighting_options_tune(long_text, &options, err, sizeof err) && strstr(err, "too long"));
}

/// The shaders' constants: percentages as shares of white; and the game's own picture cut off at white everywhere, with
/// no hue kept past it, whatever is set.
static void test_constants() {
    const WSModLightingOptions options = {.keep_hue_percent = 75, .bloom_limit_percent = 250, .halo_percent = 150};
    const WSModLightingConstants constants = wsmod_lighting_constants(&options, false, 1.0f, 1.0f);
    CHECK(constants.keep_hue == 0.75f && constants.bloom_limit == 2.5f && constants.halo == 1.5f &&
        constants.light_limit > 65504.0f);

    const WSModLightingConstants original = wsmod_lighting_constants(&options, true, 1.0f, 1.0f);
    CHECK(original.keep_hue == 0.0f && original.halo == 1.0f && original.bloom_limit == 1.0f &&
        original.sky_brightness == 1.0f &&
        original.light_limit == 1.0f);

    // a bright sky is dimmed by the day alone, however bright the night's is
    const WSModLightingOptions dimmed = {.sky_brightness_percent = 50};
    CHECK(wsmod_lighting_constants(&dimmed, false, 1.0f, 1.0f).sky_brightness == 0.5f);
    CHECK(wsmod_lighting_constants(&dimmed, false, 0.5f, 1.0f).sky_brightness == 0.75f);
    CHECK(wsmod_lighting_constants(&dimmed, false, 0.0f, 1.0f).sky_brightness == 1.0f);
}

/// What glows far away: as bright as it is without halos and HDR, and with them by what they would add close by to a thing
/// as bright as white.
static void test_far_glow() {
    const WSModSkiesGlow night = {.from = 0.2f, .strength = 0.5f};
    const WSModSkiesGlow unknown = {};
    WSModLightingOptions options = {.halo_percent = 200, .hdr_glow_percent = 250, .hdr_expand_percent = 160};
    WSModLightingConstants constants = wsmod_lighting_constants(&options, false, 1.0f, 1.0f);
    WSModFarGlow glow = wsmod_lighting_far_glow(&options, &constants, &night);
    CHECK(fabsf(glow.times - 1.9f) < 1e-5f && glow.bloom_from == 0.2f && glow.bloom_strength == 0.5f);
    CHECK(wsmod_lighting_far_glow(&options, &constants, &unknown).times == 1.0f);
    constants = wsmod_lighting_constants(&options, false, 1.0f, 3.0f);
    glow = wsmod_lighting_far_glow(&options, &constants, &night);
    CHECK(fabsf(glow.times - (powf(2.5f, 1.0f / 2.2f) + 0.9f)) < 1e-5f);
    options.halo_percent = 10; // darker than what glows
    CHECK(fabsf(wsmod_lighting_far_glow(&options, &constants, &night).times - powf(2.5f, 1.0f / 2.2f)) < 1e-5f);
}

/// HDR's keys: off, and both brightnesses on auto, which is 0, unless they are set; and the picture keeps what is past white for HDR alone, never
/// when it is the game's own.
static void test_hdr() {
    char err[256];
    WSModLightingOptions options;
    CHECK(read_options("lighting", "", read_lighting, &options, err, sizeof err) && !options.hdr &&
        options.hdr_paper_white_nits == 0 && options.hdr_peak_nits == 0 &&
        options.hdr_expand_percent == 160 && options.hdr_expand_from_percent == 60);
    static const char SET[] = "hdr = yes\nhdr_paper_white_nits = 250\nhdr_peak_nits = 800\n";
    CHECK(read_options("lighting", SET, read_lighting, &options, err, sizeof err));
    CHECK(options.hdr && options.hdr_paper_white_nits == 250 && options.hdr_peak_nits == 800);
    CHECK(read_options("lighting", "hdr_paper_white_nits = auto\nhdr_peak_nits = Auto\n", read_lighting, &options, err,
        sizeof err) && options.hdr_paper_white_nits == 0 && options.hdr_peak_nits == 0);
    CHECK(rejects("lighting", read_lighting, "hdr_paper_white_nits = 79\n", "hdr_paper_white_nits"));
    CHECK(rejects("lighting", read_lighting, "hdr_peak_nits = 10001\n", "hdr_peak_nits"));
    CHECK(wsmod_lighting_constants(&options, false, 1.0f, 2.25f).hdr == 1.0f &&
        wsmod_lighting_constants(&options, false, 1.0f, 1.0f).hdr == 0.0f &&
        wsmod_lighting_constants(&options, true, 1.0f, 2.25f).hdr == 0.0f);
    options.hdr_expand_from_percent = 75;
    CHECK(wsmod_lighting_constants(&options, false, 1.0f, 2.25f).expand_from == 0.75f);
    // what glows by itself: as far as there is room; as it is in the game's own picture
    CHECK(fabsf(wsmod_lighting_constants(&options, false, 1.0f, 2.25f).glow - 2.5f) < 1e-5f &&
        fabsf(wsmod_lighting_constants(&options, false, 1.0f, 1.5f).glow - 1.625f) < 1e-5f &&
        wsmod_lighting_constants(&options, true, 1.0f, 2.25f).glow == 1.0f);
    // the world's white: 160% at 450 nits with white at 200, no more on a brighter monitor, and less with less room
    CHECK(fabsf(wsmod_lighting_constants(&options, false, 1.0f, 2.25f).expand - 1.6f) < 1e-5f &&
        wsmod_lighting_constants(&options, false, 1.0f, 5.0f).expand == 1.6f);
    CHECK(fabsf(wsmod_lighting_constants(&options, false, 1.0f, 1.5f).expand - 1.24f) < 1e-5f &&
        fabsf(wsmod_lighting_constants(&options, false, 1.0f, 1.01f).expand - 1.0f) < 0.01f);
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
    test_far_glow();
    test_hdr();
    return check_report();
}
