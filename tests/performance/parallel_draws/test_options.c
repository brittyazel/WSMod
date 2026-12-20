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
/// means auto, 0 is refused, numbers past the cap are kept as set, text is refused, and the debug_* flags read.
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
    CHECK(rejects("parallel_draws", read_parallel_draws, "threads = 0\n", "expected auto or a number from 1"));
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


/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
