// test_options.c - host unit tests of `shadows`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/shadows/options.h"

OPTIONS_READER(read_shadows, WSModShadowsOptions, wsmod_shadows_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults, the
/// offered map sizes (and 0) kept, another size in range ignored and remembered, and a map_size or
/// shadow_darkness_percent out of range refused.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_SHADOWS_DEFAULT_SETTINGS
            WSMOD_SHADOWS_DIAGNOSTICS_SETTINGS;
    check_options("shadows", WSMOD_SHADOWS_KEYS, texts, read_shadows, sizeof(WSModShadowsOptions), false);
    check_split("shadows", WSMOD_SHADOWS_DEFAULT_SETTINGS, WSMOD_SHADOWS_DIAGNOSTICS_SETTINGS);

    // shadows: the sizes offered are kept, another size in range is not an error but the game's size is used
    WSModShadowsOptions shadows;
    CHECK(read_options("shadows", "", read_shadows, &shadows, err, sizeof err) && shadows.map_size == 8192 &&
        shadows.shadow_darkness_percent == 30 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 16384\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 16384 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 0\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 0 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 5000\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 0 && shadows.map_size_ignored == 5000);
    CHECK(rejects("shadows", read_shadows, "map_size = 16385\n", "line 2: map_size"));
    CHECK(rejects("shadows", read_shadows, "shadow_darkness_percent = 101\n", "line 2: shadow_darkness_percent"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
