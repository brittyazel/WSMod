// test_options.c - host unit tests of `terrain_detail`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/terrain_detail/options.h"

OPTIONS_READER(read_terrain_detail, WSModTerrainDetailOptions, wsmod_terrain_detail_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; debug_show_detail
/// off by default, refused as maybe, and read as yes.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_TERRAIN_DETAIL_DEFAULT_SETTINGS
        WSMOD_TERRAIN_DETAIL_DIAGNOSTICS_SETTINGS;
    check_options("terrain_detail", WSMOD_TERRAIN_DETAIL_KEYS, texts, read_terrain_detail,
                  sizeof(WSModTerrainDetailOptions), false);
    check_split("terrain_detail", WSMOD_TERRAIN_DETAIL_DEFAULT_SETTINGS,
                WSMOD_TERRAIN_DETAIL_DIAGNOSTICS_SETTINGS);

    WSModTerrainDetailOptions options;
    CHECK(read_options("terrain_detail", "", read_terrain_detail, &options, err, sizeof err) &&
        !options.debug_show_detail);
    CHECK(rejects("terrain_detail", read_terrain_detail, "debug_show_detail = maybe\n",
        "line 2: debug_show_detail"));
    CHECK(read_options("terrain_detail", "debug_show_detail = yes\n", read_terrain_detail, &options, err,
        sizeof err) && options.debug_show_detail);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
