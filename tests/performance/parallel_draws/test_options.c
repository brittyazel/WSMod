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
        !options.threads_auto && options.threads == 0);
    CHECK(read_options("parallel_draws", "threads = 3\n", read_parallel_draws, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(read_options("parallel_draws", "threads = AUTO\n", read_parallel_draws, &options, err, sizeof err) &&
        options.threads_auto);
    CHECK(rejects("parallel_draws", read_parallel_draws, "threads = 8\n", "auto or a number from 0 to 7"));
    CHECK(rejects("parallel_draws", read_parallel_draws, "threads = some\n", "auto or a number from 0 to 7"));
    CHECK(read_options("parallel_draws", "debug_log_passes = yes\n", read_parallel_draws, &options, err,
        sizeof err) && options.debug_log_passes);
    CHECK(read_options("parallel_draws", "debug_log_cost = yes\n", read_parallel_draws, &options, err, sizeof err) &&
        options.debug_log_cost);
}

static void test_threads() {
    const WSModParallelDrawsOptions automatic = {.threads_auto = true};
    CHECK(wsmod_parallel_draws_threads(&automatic, 8, 16) == 4); // the user's 5800X3D: as job_workers' 4
    CHECK(wsmod_parallel_draws_threads(&automatic, 4, 8) == 2);
    CHECK(wsmod_parallel_draws_threads(&automatic, 2, 4) == 2); // at least 2
    CHECK(wsmod_parallel_draws_threads(&automatic, 0, 16) == 4); // cores unknown: a quarter of the CPUs
    CHECK(wsmod_parallel_draws_threads(&automatic, 32, 64) == 7); // at most 7
    const WSModParallelDrawsOptions set = {.threads = 1};
    CHECK(wsmod_parallel_draws_threads(&set, 8, 16) == 1);
    const WSModParallelDrawsOptions none = {.threads = 0};
    CHECK(wsmod_parallel_draws_threads(&none, 8, 16) == 0);
}

int main() {
    test_options();
    test_threads();
    return check_report();
}
