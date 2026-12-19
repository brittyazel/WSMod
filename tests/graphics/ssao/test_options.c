// test_options.c - host unit tests of `ssao`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/ssao/options.h"

OPTIONS_READER(read_ssao, WSModSsaoOptions, wsmod_ssao_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults, a
/// strength, detail_strength or direct_light_percent out of range refused, and detail_strength = 0 with
/// half_resolution = yes read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_SSAO_DEFAULT_SETTINGS
            WSMOD_SSAO_DIAGNOSTICS_SETTINGS;
    check_options("ssao", WSMOD_SSAO_KEYS, texts, read_ssao, sizeof(WSModSsaoOptions), false);
    check_split("ssao", WSMOD_SSAO_DEFAULT_SETTINGS, WSMOD_SSAO_DIAGNOSTICS_SETTINGS);

    // ssao: the defaults, values out of range, the detail pass off
    WSModSsaoOptions ssao;
    CHECK(read_options("ssao", "", read_ssao, &ssao, err, sizeof err) && ssao.strength == 250 &&
        ssao.direct_light_percent == 50 && ssao.detail_strength == 250 && !ssao.half_resolution &&
        !ssao.debug_show_ao && !ssao.debug_log_cost && !ssao.debug_ao_trace);
    CHECK(rejects("ssao", read_ssao, "strength = 401\n", "line 2: strength: expected a number from 0 to 400"));
    CHECK(rejects("ssao", read_ssao, "detail_strength = 401\n", "line 2: detail_strength"));
    CHECK(rejects("ssao", read_ssao, "direct_light_percent = 101\n", "line 2: direct_light_percent"));
    CHECK(read_options("ssao", "detail_strength = 0\nhalf_resolution = yes\n", read_ssao, &ssao, err,
        sizeof err) && ssao.detail_strength == 0 && ssao.half_resolution);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
