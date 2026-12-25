// test_options.c - host unit tests of `godrays`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/godrays/options.h"

#include <string.h>

OPTIONS_READER(read_godrays, WSModGodraysOptions, wsmod_godrays_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini.
static void test_options() {
    static const char texts[] = WSMOD_GODRAYS_DEFAULT_SETTINGS WSMOD_GODRAYS_DIAGNOSTICS_SETTINGS;
    check_options("godrays", WSMOD_GODRAYS_KEYS, texts, read_godrays, sizeof(WSModGodraysOptions), false);
    check_split("godrays", WSMOD_GODRAYS_DEFAULT_SETTINGS, WSMOD_GODRAYS_DIAGNOSTICS_SETTINGS);

    char err[256];
    WSModGodraysOptions options;
    CHECK(read_options("godrays", "", read_godrays, &options, err, sizeof err) && !options.debug_tune &&
        !options.debug_log_cost && options.look.strength_percent > 0 && !options.look.show_only);
    CHECK(read_options("godrays", "debug_tune = yes\n", read_godrays, &options, err, sizeof err) &&
        options.debug_tune);
}

/// debug_tune's file: what it sets is read, the rest is as fixed, and a wrong file changes nothing.
static void test_look() {
    char err[256];
    WSModGodraysLook fixed;
    CHECK(wsmod_godrays_look_read("", &fixed, err, sizeof err));
    WSModGodraysLook look;
    CHECK(wsmod_godrays_look_read("strength_percent = 250\nshow_only = yes\n", &look, err, sizeof err));
    CHECK(look.strength_percent == 250 && look.show_only && look.reach_m == fixed.reach_m &&
        look.haze_percent == fixed.haze_percent);

    const WSModGodraysLook before = look;
    CHECK(!wsmod_godrays_look_read("strength_percent = 1\nstrenth = 2\n", &look, err, sizeof err));
    CHECK(strstr(err, "strenth") != nullptr);
    CHECK(!wsmod_godrays_look_read("reach_m = 5\n", &look, err, sizeof err));
    // heights that do not rise would have the shader divide by 0
    CHECK(!wsmod_godrays_look_read("none_below_m = 35\n", &look, err, sizeof err));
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
