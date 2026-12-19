// test_options.c - host unit tests of `terrain_fine_detail`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/terrain_fine_detail/options.h"

OPTIONS_READER(read_terrain_fine_detail, WSModTerrainFineDetailOptions, wsmod_terrain_fine_detail_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults (both
/// debug_* keys off), debug_show_detail = maybe refused, and debug_log_cost = yes read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_TERRAIN_FINE_DETAIL_DEFAULT_SETTINGS
            WSMOD_TERRAIN_FINE_DETAIL_DIAGNOSTICS_SETTINGS;
    check_options("terrain_fine_detail", WSMOD_TERRAIN_FINE_DETAIL_KEYS, texts, read_terrain_fine_detail,
                  sizeof(WSModTerrainFineDetailOptions), false);
    check_split("terrain_fine_detail", WSMOD_TERRAIN_FINE_DETAIL_DEFAULT_SETTINGS,
                WSMOD_TERRAIN_FINE_DETAIL_DIAGNOSTICS_SETTINGS);

    WSModTerrainFineDetailOptions options;
    CHECK(read_options("terrain_fine_detail", "", read_terrain_fine_detail, &options, err, sizeof err) &&
        !options.debug_log_cost && !options.debug_show_detail);
    CHECK(rejects("terrain_fine_detail", read_terrain_fine_detail, "debug_show_detail = maybe\n",
        "line 2: debug_show_detail"));
    CHECK(read_options("terrain_fine_detail", "debug_log_cost = yes\n", read_terrain_fine_detail, &options, err,
        sizeof err) && options.debug_log_cost);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
