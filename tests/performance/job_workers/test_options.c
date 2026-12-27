// test_options.c - host unit tests of `job_workers`' `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/job_workers/options.h"

OPTIONS_READER(read_job_workers, WSModJobWorkersOptions, wsmod_job_workers_options_read)

/// Runs the checks every feature's options get, with debug_log_levels only in diagnostics.ini; workers unset or auto
/// means auto, 0 is refused, a number is kept even past what the game would start, and text is refused.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_JOB_WORKERS_DEFAULT_SETTINGS
        WSMOD_JOB_WORKERS_DIAGNOSTICS_SETTINGS;
    check_options("job_workers", WSMOD_JOB_WORKERS_KEYS, texts, read_job_workers, sizeof(WSModJobWorkersOptions),
                  false);
    check_split("job_workers", WSMOD_JOB_WORKERS_DEFAULT_SETTINGS, WSMOD_JOB_WORKERS_DIAGNOSTICS_SETTINGS);
    WSModJobWorkersOptions options;
    CHECK(read_options("job_workers", "", read_job_workers, &options, err, sizeof err) && options.workers_auto &&
        !options.debug_log_levels);
    CHECK(read_options("job_workers", "workers = 6\n", read_job_workers, &options, err, sizeof err) &&
        !options.workers_auto && options.workers == 6);
    CHECK(read_options("job_workers", "workers = auto\n", read_job_workers, &options, err, sizeof err) &&
        options.workers_auto);
    CHECK(rejects("job_workers", read_job_workers, "workers = 0\n", "expected auto or a number from 1"));
    CHECK(read_options("job_workers", "workers = 64\n", read_job_workers, &options, err, sizeof err) &&
        !options.workers_auto && options.workers == 64); // too many: capped later, not refused
    CHECK(rejects("job_workers", read_job_workers, "workers = some\n", "expected auto or a number"));
}

/// wsmod_job_workers_count gives auto one worker per physical core (half the logical CPUs when the cores are unknown),
/// at least 1, and caps auto or a set number at the logical CPUs and at the game's own limit of 32.
static void test_count() {
    const WSModJobWorkersOptions automatic = {.workers_auto = true};
    CHECK(wsmod_job_workers_count(&automatic, 16, 8) == 8); // the user's 5800X3D: one per core
    CHECK(wsmod_job_workers_count(&automatic, 32, 16) == 16);
    CHECK(wsmod_job_workers_count(&automatic, 4, 4) == 4); // no SMT: every logical CPU
    CHECK(wsmod_job_workers_count(&automatic, 16, 0) == 8); // cores unknown: half the logical CPUs
    CHECK(wsmod_job_workers_count(&automatic, 1, 0) == 1); // never none
    CHECK(wsmod_job_workers_count(&automatic, 96, 48) == 32); // never more than the game would start
    CHECK(wsmod_job_workers_count(&automatic, 96, 0) == 32); // half of them is still past the limit
    const WSModJobWorkersOptions six = {.workers = 6};
    CHECK(wsmod_job_workers_count(&six, 16, 8) == 6); // set: taken as it is
    const WSModJobWorkersOptions many = {.workers = 64};
    CHECK(wsmod_job_workers_count(&many, 16, 8) == 16); // too many: capped at the logical CPUs
}

/// Runs test_options and test_count.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_count();
    return check_report();
}
