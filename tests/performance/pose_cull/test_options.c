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

/// Runs the checks every feature's options get, with the debug_* key only in diagnostics.ini; the defaults, a wrong
/// flag refused, and each key read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_POSE_CULL_DEFAULT_SETTINGS
        WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS;
    check_options("pose_cull", WSMOD_POSE_CULL_KEYS, texts, read_pose_cull,
                  sizeof(WSModPoseCullOptions), false);
    check_split("pose_cull", WSMOD_POSE_CULL_DEFAULT_SETTINGS, WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS);
    WSModPoseCullOptions options;
    CHECK(read_options("pose_cull", "", read_pose_cull, &options, err, sizeof err) &&
        options.skip_unseen && !options.debug_log_cost);
    CHECK(read_options("pose_cull", "skip_unseen = no\n", read_pose_cull, &options, err, sizeof err) &&
        !options.skip_unseen);
    CHECK(rejects("pose_cull", read_pose_cull, "skip_unseen = maybe\n", "line 2: skip_unseen"));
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
