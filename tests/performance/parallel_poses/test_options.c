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

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; threads unset or auto
/// means auto, 0 and text are refused, a number past the cap is kept as set, and the debug_* flags read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS
        WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS;
    check_options("parallel_poses", WSMOD_PARALLEL_POSES_KEYS, texts, read_parallel_poses,
                  sizeof(WSModParallelPosesOptions), false);
    check_split("parallel_poses", WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS, WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS);
    WSModParallelPosesOptions options;
    CHECK(read_options("parallel_poses", "", read_parallel_poses, &options, err, sizeof err) &&
        options.threads_auto && !options.debug_log_cost && !options.debug_check && !options.debug_log_visibility);
    CHECK(read_options("parallel_poses", "threads = 3\n", read_parallel_poses, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(read_options("parallel_poses", "threads = AUTO\n", read_parallel_poses, &options, err, sizeof err) &&
        options.threads_auto);
    CHECK(rejects("parallel_poses", read_parallel_poses, "threads = 0\n", "expected auto or a number from 1"));
    CHECK(read_options("parallel_poses", "threads = 64\n", read_parallel_poses, &options, err, sizeof err) &&
        options.threads == 64); // too many: capped later, not refused
    CHECK(read_options("parallel_poses", "debug_log_cost = yes\n", read_parallel_poses, &options, err, sizeof err) &&
        options.debug_log_cost);
    CHECK(read_options("parallel_poses", "debug_check = yes\n", read_parallel_poses, &options, err, sizeof err) &&
        options.debug_check);
    CHECK(read_options("parallel_poses", "debug_log_visibility = yes\n", read_parallel_poses, &options, err,
        sizeof err) && options.debug_log_visibility);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
