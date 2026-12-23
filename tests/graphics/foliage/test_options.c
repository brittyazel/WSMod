// test_options.c - host unit tests of `foliage`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/foliage/options.h"

OPTIONS_READER(read_foliage, WSModFoliageOptions, wsmod_foliage_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults, a
/// density out of range and a wrong flag refused, and the keys read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_FOLIAGE_DEFAULT_SETTINGS WSMOD_FOLIAGE_DIAGNOSTICS_SETTINGS;
    check_options("foliage", WSMOD_FOLIAGE_KEYS, texts, read_foliage,
                  sizeof(WSModFoliageOptions), false);
    check_split("foliage", WSMOD_FOLIAGE_DEFAULT_SETTINGS, WSMOD_FOLIAGE_DIAGNOSTICS_SETTINGS);
    WSModFoliageOptions options;
    CHECK(read_options("foliage", "", read_foliage, &options, err, sizeof err) &&
        options.density_percent == 300 && !options.debug_log_squares && !options.debug_tune);
    CHECK(rejects("foliage", read_foliage, "density_percent = 99\n",
        "line 2: density_percent: expected a number from 100 to 700"));
    CHECK(rejects("foliage", read_foliage, "density_percent = 701\n", "line 2: density_percent"));
    CHECK(rejects("foliage", read_foliage, "debug_log_squares = maybe\n", "line 2: debug_log_squares"));
    CHECK(read_options("foliage", "density_percent = 350\ndebug_log_squares = yes\n", read_foliage, &options, err,
        sizeof err) && options.density_percent == 350 && options.debug_log_squares);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
