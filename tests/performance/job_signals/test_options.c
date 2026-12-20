// test_options.c - host unit tests of `job_signals`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/job_signals/options.h"

OPTIONS_READER(read_job_signals, WSModJobSignalsOptions, wsmod_job_signals_options_read)

/// Runs the checks every feature's options get, with the debug_* key only in diagnostics.ini (it has no other keys);
/// the default (off), a wrong flag refused, and the key read.
static void test_options() {
    char err[256];
    check_options("job_signals", WSMOD_JOB_SIGNALS_KEYS, WSMOD_JOB_SIGNALS_DIAGNOSTICS_SETTINGS,
                  read_job_signals, sizeof(WSModJobSignalsOptions), false);
    check_split("job_signals", "", WSMOD_JOB_SIGNALS_DIAGNOSTICS_SETTINGS);
    WSModJobSignalsOptions options;
    CHECK(read_options("job_signals", "", read_job_signals, &options, err, sizeof err) &&
        !options.debug_log_counts);
    CHECK(rejects("job_signals", read_job_signals, "debug_log_counts = maybe\n", "line 2: debug_log_counts"));
    CHECK(read_options("job_signals", "debug_log_counts = yes\n", read_job_signals, &options, err, sizeof err) &&
        options.debug_log_counts);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
