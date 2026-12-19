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
    CHECK(read_options("job_workers", "workers = 0\n", read_job_workers, &options, err, sizeof err) &&
        options.workers_auto); // as older settings files have it
    CHECK(rejects("job_workers", read_job_workers, "workers = 33\n", "auto or a number from 0 to 32"));
}

static void test_count() {
    const WSModJobWorkersOptions automatic = {.workers_auto = true};
    CHECK(wsmod_job_workers_count(&automatic, 16, 8) == 4); // half the cores
    CHECK(wsmod_job_workers_count(&automatic, 32, 16) == 8);
    CHECK(wsmod_job_workers_count(&automatic, 4, 2) == 2); // at least 2
    CHECK(wsmod_job_workers_count(&automatic, 16, 0) == 4); // cores unknown: a quarter of the logical CPUs
    CHECK(wsmod_job_workers_count(&automatic, 2, 0) == 2);
    CHECK(wsmod_job_workers_count(&automatic, 1, 1) == 1); // never more than the game would start
    CHECK(wsmod_job_workers_count(&automatic, 0, 0) == 1); // never none
    const WSModJobWorkersOptions six = {.workers = 6};
    CHECK(wsmod_job_workers_count(&six, 16, 8) == 6); // set: taken as it is
    const WSModJobWorkersOptions twelve = {.workers = 12};
    CHECK(wsmod_job_workers_count(&twelve, 4, 2) == 4);
}

int main() {
    test_options();
    test_count();
    return check_report();
}
