// test_options.c - host unit tests of `parallel_poses`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/parallel_poses/options.h"

OPTIONS_READER(read_parallel_poses, WSModParallelPosesOptions, wsmod_parallel_poses_options_read)

/// Runs the checks every feature's options get, with the debug_* key only in diagnostics.ini; the defaults, a wrong
/// flag refused, and each key read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS
        WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS;
    check_options("parallel_poses", WSMOD_PARALLEL_POSES_KEYS, texts, read_parallel_poses,
                  sizeof(WSModParallelPosesOptions), false);
    check_split("parallel_poses", WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS, WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS);
    WSModParallelPosesOptions options;
    CHECK(read_options("parallel_poses", "", read_parallel_poses, &options, err, sizeof err) &&
        options.skip_unseen && !options.debug_log_cost);
    CHECK(read_options("parallel_poses", "skip_unseen = no\n", read_parallel_poses, &options, err, sizeof err) &&
        !options.skip_unseen);
    CHECK(rejects("parallel_poses", read_parallel_poses, "skip_unseen = maybe\n", "line 2: skip_unseen"));
    CHECK(read_options("parallel_poses", "debug_log_cost = yes\n", read_parallel_poses, &options, err, sizeof err) &&
        options.debug_log_cost);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
