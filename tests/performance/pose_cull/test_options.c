// test_options.c - host unit tests of `pose_cull`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/pose_cull/options.h"

OPTIONS_READER(read_pose_cull, WSModPoseCullOptions, wsmod_pose_cull_options_read)

/// Runs the checks every feature's options get, with the debug_* key only in diagnostics.ini (it has no other keys);
/// the default (off), a wrong flag refused, and the key read.
static void test_options() {
    char err[256];
    check_options("pose_cull", WSMOD_POSE_CULL_KEYS, WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS, read_pose_cull,
                  sizeof(WSModPoseCullOptions), false);
    check_split("pose_cull", "", WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS);
    WSModPoseCullOptions options;
    CHECK(read_options("pose_cull", "", read_pose_cull, &options, err, sizeof err) && !options.debug_log_cost);
    CHECK(rejects("pose_cull", read_pose_cull, "debug_log_cost = maybe\n", "line 2: debug_log_cost"));
    CHECK(read_options("pose_cull", "debug_log_cost = yes\n", read_pose_cull, &options, err, sizeof err) &&
        options.debug_log_cost);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
