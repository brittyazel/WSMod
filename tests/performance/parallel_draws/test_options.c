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
    check_options("parallel_draws", WSMOD_PARALLEL_DRAWS_KEYS, WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS,
                  read_parallel_draws, sizeof(WSModParallelDrawsOptions), false);
    WSModParallelDrawsOptions options;
    CHECK(read_options("parallel_draws", "", read_parallel_draws, &options, err, sizeof err) &&
        options.threads == 2 && !options.debug_log_cost);
    CHECK(read_options("parallel_draws", "threads = 0\n", read_parallel_draws, &options, err, sizeof err) &&
        options.threads == 0);
    CHECK(rejects("parallel_draws", read_parallel_draws, "threads = 8\n", "from 0 to 7"));
    CHECK(read_options("parallel_draws", "debug_log_cost = yes\n", read_parallel_draws, &options, err, sizeof err) &&
        options.debug_log_cost);
}

int main() {
    test_options();
    return check_report();
}
