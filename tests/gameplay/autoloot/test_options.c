// test_options.c - host unit tests of `autoloot`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "gameplay/autoloot/options.h"

OPTIONS_READER(read_autoloot, WSModAutolootOptions, wsmod_autoloot_options_read)

/// Runs the checks every feature's options get; the default, the other value, and one that is none refused.
static void test_options() {
    char err[256];
    check_options("autoloot", WSMOD_AUTOLOOT_KEYS, WSMOD_AUTOLOOT_DEFAULT_SETTINGS, read_autoloot,
                  sizeof(WSModAutolootOptions));
    WSModAutolootOptions options;
    CHECK(read_options("autoloot", "", read_autoloot, &options, err, sizeof err) && !options.in_groups);
    CHECK(read_options("autoloot", "in_groups = yes\n", read_autoloot, &options, err, sizeof err));
    CHECK(options.in_groups);
    CHECK(rejects("autoloot", read_autoloot, "in_groups = maybe\n", "line 2: in_groups"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
