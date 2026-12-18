// test_options.c - host unit tests of `terrain_detail`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/terrain_detail/options.h"

OPTIONS_READER(read_terrain_detail, WSModTerrainDetailOptions, wsmod_terrain_detail_options_read)

static void test_options() {
    char err[256];
    check_options("terrain_detail", WSMOD_TERRAIN_DETAIL_KEYS, WSMOD_TERRAIN_DETAIL_DEFAULT_SETTINGS,
                  read_terrain_detail, sizeof(WSModTerrainDetailOptions), false);

    WSModTerrainDetailOptions options;
    CHECK(read_options("terrain_detail", "", read_terrain_detail, &options, err, sizeof err) &&
        !options.debug_log_cost && !options.debug_show_detail);
    CHECK(rejects("terrain_detail", read_terrain_detail, "debug_show_detail = maybe\n", "line 2: debug_show_detail"));
    CHECK(read_options("terrain_detail", "debug_log_cost = yes\n", read_terrain_detail, &options, err, sizeof err) &&
        options.debug_log_cost);
}

int main() {
    test_options();
    return check_report();
}
