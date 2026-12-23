// test_options.c - host unit tests of `lighting`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/lighting/options.h"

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
        !options.debug_log_clipped && options.highlight_start_percent == 80 && options.bloom_limit_percent == 200);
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
    CHECK(original.highlight_start > 65504.0f && original.bloom_limit == 1.0f && original.light_limit == 1.0f);
}

/// Runs test_options and test_constants.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_constants();
    return check_report();
}
