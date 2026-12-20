// test_job_system.c - host unit tests of `src/core/job_system`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "core/job_system.h"

/// Before job_workers says its count (it is off): auto is the game's own count, one per logical CPU, at most 32.
static void test_threads_without_job_workers() {
    CHECK(wsmod_job_system_workers() == 0);
    CHECK(wsmod_job_system_threads(true, 0, 16) == 16);
    CHECK(wsmod_job_system_threads(true, 0, 64) == WSMOD_JOB_SYSTEM_MAX_THREADS);
    CHECK(wsmod_job_system_threads(true, 0, 1) == 1); // one CPU: the main thread alone
}

/// Once job_workers has said 8: auto is 8, the main thread counted, so a feature starts 7 of its own; a set number
/// is taken as it is, and auto or a number is capped at the logical CPUs and 32, never below 1.
static void test_threads_with_job_workers() {
    wsmod_job_system_set_workers(8);
    CHECK(wsmod_job_system_workers() == 8);
    CHECK(wsmod_job_system_threads(true, 0, 16) == 8); // the main thread and 7 more
    CHECK(wsmod_job_system_threads(true, 0, 4) == 4); // at most the logical CPUs
    CHECK(wsmod_job_system_threads(false, 3, 16) == 3); // set: taken as it is
    CHECK(wsmod_job_system_threads(false, 1, 16) == 1); // the main thread alone
    CHECK(wsmod_job_system_threads(false, 64, 16) == 16); // too many: capped at the logical CPUs
    CHECK(wsmod_job_system_threads(false, 64, 64) == WSMOD_JOB_SYSTEM_MAX_THREADS); // and at 32
    CHECK(wsmod_job_system_threads(false, 0, 16) == 1); // never none (the options refuse 0 before this)
    wsmod_job_system_set_workers(0); // ignored
    CHECK(wsmod_job_system_workers() == 8);
}

/// Runs test_threads_without_job_workers, then test_threads_with_job_workers (which sets the count for good).
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_threads_without_job_workers();
    test_threads_with_job_workers();
    return check_report();
}
