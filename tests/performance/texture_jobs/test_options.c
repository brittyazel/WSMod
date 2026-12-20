// test_options.c - host unit tests of `texture_jobs`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/texture_jobs/options.h"

OPTIONS_READER(read_texture_jobs, WSModTextureJobsOptions, wsmod_texture_jobs_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults (threads
/// auto, loads started off the main thread, both debug flags off), a wrong flag and threads = 0 refused, a number past
/// the cap kept as set, and each key read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_TEXTURE_JOBS_DEFAULT_SETTINGS WSMOD_TEXTURE_JOBS_DIAGNOSTICS_SETTINGS;
    check_options("texture_jobs", WSMOD_TEXTURE_JOBS_KEYS, texts, read_texture_jobs,
                  sizeof(WSModTextureJobsOptions), false);
    check_split("texture_jobs", WSMOD_TEXTURE_JOBS_DEFAULT_SETTINGS, WSMOD_TEXTURE_JOBS_DIAGNOSTICS_SETTINGS);
    WSModTextureJobsOptions options;
    CHECK(read_options("texture_jobs", "", read_texture_jobs, &options, err, sizeof err) &&
        options.threads_auto && options.start_loads_off_main && !options.debug_log_counts && !options.debug_check);
    CHECK(read_options("texture_jobs", "start_loads_off_main = no\n", read_texture_jobs, &options, err,
        sizeof err) && !options.start_loads_off_main);
    CHECK(read_options("texture_jobs", "threads = 3\n", read_texture_jobs, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(rejects("texture_jobs", read_texture_jobs, "threads = 0\n", "expected auto or a number from 1"));
    CHECK(read_options("texture_jobs", "threads = 64\n", read_texture_jobs, &options, err, sizeof err) &&
        options.threads == 64); // too many: capped later, not refused
    CHECK(rejects("texture_jobs", read_texture_jobs, "debug_check = maybe\n", "line 2: debug_check"));
    CHECK(read_options("texture_jobs", "debug_log_counts = yes\n", read_texture_jobs, &options, err,
        sizeof err) && options.debug_log_counts && !options.debug_check);
    CHECK(read_options("texture_jobs", "debug_check = yes\n", read_texture_jobs, &options, err,
        sizeof err) && options.debug_check);
}

/// wsmod_texture_jobs_threads gives auto the job system's workers (the logical CPUs when job_workers did not set
/// them), and caps auto or a set number at the logical CPUs and 32.
static void test_threads() {
    const WSModTextureJobsOptions automatic = {.threads_auto = true};
    CHECK(wsmod_texture_jobs_threads(&automatic, 8, 16) == 8);
    CHECK(wsmod_texture_jobs_threads(&automatic, 0, 16) == 16);
    CHECK(wsmod_texture_jobs_threads(&automatic, 0, 64) == 32);
    CHECK(wsmod_texture_jobs_threads(&automatic, 8, 4) == 4);
    const WSModTextureJobsOptions set = {.threads = 3};
    CHECK(wsmod_texture_jobs_threads(&set, 8, 16) == 3);
    const WSModTextureJobsOptions many = {.threads = 64};
    CHECK(wsmod_texture_jobs_threads(&many, 8, 16) == 16);
}

/// Runs test_options and test_threads.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_threads();
    return check_report();
}
