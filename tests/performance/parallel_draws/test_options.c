// test_options.c - host unit tests of `parallel_draws`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/parallel_draws/options.h"

OPTIONS_READER(read_parallel_draws, WSModParallelDrawsOptions, wsmod_parallel_draws_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; threads unset or auto
/// means auto, 0 and numbers past the cap are kept as set, text is refused, and the debug_* flags read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS
            WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS;
    check_options("parallel_draws", WSMOD_PARALLEL_DRAWS_KEYS, texts, read_parallel_draws,
                  sizeof(WSModParallelDrawsOptions), false);
    check_split("parallel_draws", WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS, WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS);
    WSModParallelDrawsOptions options;
    CHECK(read_options("parallel_draws", "", read_parallel_draws, &options, err, sizeof err) &&
        options.threads_auto && !options.debug_log_cost && !options.debug_log_passes);
    CHECK(read_options("parallel_draws", "threads = 0\n", read_parallel_draws, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 0); // as older settings files may have it: the main thread alone
    CHECK(read_options("parallel_draws", "threads = 3\n", read_parallel_draws, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(read_options("parallel_draws", "threads = AUTO\n", read_parallel_draws, &options, err, sizeof err) &&
        options.threads_auto);
    CHECK(read_options("parallel_draws", "threads = 64\n", read_parallel_draws, &options, err, sizeof err) &&
        options.threads == 64); // too many: capped later, not refused
    CHECK(rejects("parallel_draws", read_parallel_draws, "threads = some\n", "expected auto or a number"));
    CHECK(read_options("parallel_draws", "debug_log_passes = yes\n", read_parallel_draws, &options, err,
        sizeof err) && options.debug_log_passes);
    CHECK(read_options("parallel_draws", "debug_log_cost = yes\n", read_parallel_draws, &options, err, sizeof err) &&
        options.debug_log_cost);
}

/// wsmod_parallel_draws_recorders, which counts the main thread, gives auto the job system's workers (the logical CPUs
/// when job_workers did not set them), caps auto or a set number at the logical CPUs and 32, and turns 0 into 1.
static void test_recorders() {
    const WSModParallelDrawsOptions automatic = {.threads_auto = true};
    CHECK(wsmod_parallel_draws_recorders(&automatic, 8, 16) == 8); // the job system's workers, the main thread one
    CHECK(wsmod_parallel_draws_recorders(&automatic, 0, 16) == 16); // job_workers off: the game's own count
    CHECK(wsmod_parallel_draws_recorders(&automatic, 0, 64) == 32); // at most 32
    CHECK(wsmod_parallel_draws_recorders(&automatic, 8, 4) == 4); // at most the logical CPUs
    const WSModParallelDrawsOptions four = {.threads = 4};
    CHECK(wsmod_parallel_draws_recorders(&four, 8, 16) == 4); // set: taken as it is
    const WSModParallelDrawsOptions many = {.threads = 64};
    CHECK(wsmod_parallel_draws_recorders(&many, 8, 16) == 16); // too many: capped at the logical CPUs
    const WSModParallelDrawsOptions one = {.threads = 1};
    CHECK(wsmod_parallel_draws_recorders(&one, 8, 16) == 1); // the main thread alone
    const WSModParallelDrawsOptions none = {.threads = 0};
    CHECK(wsmod_parallel_draws_recorders(&none, 8, 16) == 1); // 0 as older files have it: the main thread alone
}

/// Runs test_options and test_recorders.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_recorders();
    return check_report();
}
