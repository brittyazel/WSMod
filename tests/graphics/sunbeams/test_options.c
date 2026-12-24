// test_options.c - host unit tests of `sunbeams`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/sunbeams/options.h"

#include <string.h>

OPTIONS_READER(read_sunbeams, WSModSunbeamsOptions, wsmod_sunbeams_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini.
static void test_options() {
    static const char texts[] = WSMOD_SUNBEAMS_DEFAULT_SETTINGS WSMOD_SUNBEAMS_DIAGNOSTICS_SETTINGS;
    check_options("sunbeams", WSMOD_SUNBEAMS_KEYS, texts, read_sunbeams, sizeof(WSModSunbeamsOptions), false);
    check_split("sunbeams", WSMOD_SUNBEAMS_DEFAULT_SETTINGS, WSMOD_SUNBEAMS_DIAGNOSTICS_SETTINGS);

    char err[256];
    WSModSunbeamsOptions options;
    CHECK(read_options("sunbeams", "", read_sunbeams, &options, err, sizeof err) && !options.debug_tune &&
        !options.debug_log_cost && options.look.strength_percent > 0 && !options.look.show_only);
    CHECK(read_options("sunbeams", "debug_tune = yes\n", read_sunbeams, &options, err, sizeof err) &&
        options.debug_tune);
}

/// debug_tune's file: what it sets is read, the rest is as fixed, and a wrong file changes nothing.
static void test_look() {
    char err[256];
    WSModSunbeamsLook fixed;
    CHECK(wsmod_sunbeams_look_read("", &fixed, err, sizeof err));
    WSModSunbeamsLook look;
    CHECK(wsmod_sunbeams_look_read("strength_percent = 250\nshow_only = yes\n", &look, err, sizeof err));
    CHECK(look.strength_percent == 250 && look.show_only && look.reach_m == fixed.reach_m &&
        look.haze_percent == fixed.haze_percent);

    const WSModSunbeamsLook before = look;
    CHECK(!wsmod_sunbeams_look_read("strength_percent = 1\nstrenth = 2\n", &look, err, sizeof err));
    CHECK(strstr(err, "strenth") != nullptr);
    CHECK(!wsmod_sunbeams_look_read("reach_m = 5\n", &look, err, sizeof err));
    // heights that do not rise would have the shader divide by 0
    CHECK(!wsmod_sunbeams_look_read("none_below_m = 35\n", &look, err, sizeof err));
    CHECK(strstr(err, "full_above_m") != nullptr);
    CHECK(memcmp(&look, &before, sizeof look) == 0);
}

/// Runs both.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_look();
    return check_report();
}
