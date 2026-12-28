// test_job_choice.c - host unit tests of `texture_jobs`' `job_choice`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/texture_jobs/job_choice.h"

/// What depends on a light job is light or refused, never the game's, and the switch does not change that.
static void test_on_light() {
    for (int off = 0; off <= 1; off++) {
        CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_LIGHT, true, off) == WSMOD_JOB_LIGHT);
        CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_LIGHT, false, off) == WSMOD_JOB_REFUSED);
    }
}

/// What depends on a job of the game's is the game's.
static void test_on_games() {
    for (int off = 0; off <= 1; off++) {
        CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_GAMES, true, off) == WSMOD_JOB_GAMES);
        CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_GAMES, false, off) == WSMOD_JOB_GAMES);
    }
}

/// What depends on nothing is light if it is a texture load's, unless the switch is on.
static void test_on_nothing() {
    CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_NOTHING, true, false) == WSMOD_JOB_LIGHT);
    CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_NOTHING, true, true) == WSMOD_JOB_GAMES);
    CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_NOTHING, false, false) == WSMOD_JOB_GAMES);
    CHECK(wsmod_job_choice(WSMOD_DEPENDS_ON_NOTHING, false, true) == WSMOD_JOB_GAMES);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_on_light();
    test_on_games();
    test_on_nothing();
    return check_report();
}
