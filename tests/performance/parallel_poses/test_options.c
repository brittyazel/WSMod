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

/// wsmod_parallel_poses_threads gives auto the job system's workers (the logical CPUs when job_workers did not set
/// them), and caps auto or a set number at the logical CPUs and 32.
static void test_threads() {
    const WSModParallelPosesOptions automatic = {.threads_auto = true};
    CHECK(wsmod_parallel_poses_threads(&automatic, 8, 16) == 8); // the job system's workers
    CHECK(wsmod_parallel_poses_threads(&automatic, 0, 16) == 16); // job_workers off: the game's own count
    CHECK(wsmod_parallel_poses_threads(&automatic, 0, 64) == 32); // at most 32
    CHECK(wsmod_parallel_poses_threads(&automatic, 8, 4) == 4); // at most the logical CPUs
    const WSModParallelPosesOptions set = {.threads = 3};
    CHECK(wsmod_parallel_poses_threads(&set, 8, 16) == 3); // set: taken as it is
    const WSModParallelPosesOptions many = {.threads = 64};
    CHECK(wsmod_parallel_poses_threads(&many, 8, 16) == 16); // too many: capped at the logical CPUs
}

/// Runs test_options and test_threads.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_threads();
    return check_report();
}
