// test_options.c - host unit tests of `parallel_sorts`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/parallel_sorts/options.h"

OPTIONS_READER(read_parallel_sorts, WSModParallelSortsOptions, wsmod_parallel_sorts_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini (it has no other keys);
/// the defaults (both flags off), a wrong flag refused, and each key read.
static void test_options() {
    char err[256];
    check_options("parallel_sorts", WSMOD_PARALLEL_SORTS_KEYS, WSMOD_PARALLEL_SORTS_DIAGNOSTICS_SETTINGS,
                  read_parallel_sorts, sizeof(WSModParallelSortsOptions), false);
    check_split("parallel_sorts", "", WSMOD_PARALLEL_SORTS_DIAGNOSTICS_SETTINGS);
    WSModParallelSortsOptions options;
    CHECK(read_options("parallel_sorts", "", read_parallel_sorts, &options, err, sizeof err) &&
        !options.debug_log_counts && !options.debug_check);
    CHECK(rejects("parallel_sorts", read_parallel_sorts, "debug_check = maybe\n", "line 2: debug_check"));
    CHECK(read_options("parallel_sorts", "debug_log_counts = yes\n", read_parallel_sorts, &options, err,
        sizeof err) && options.debug_log_counts && !options.debug_check);
    CHECK(read_options("parallel_sorts", "debug_check = yes\n", read_parallel_sorts, &options, err, sizeof err) &&
        options.debug_check && !options.debug_log_counts);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
