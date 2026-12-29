// check.h - what every host unit test is written with: CHECK, the failure count, and the report main returns
//
// A failed check prints its file and line and counts; the test keeps going, so one run shows every failure.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TESTS_CHECK_H
#define WSMOD_TESTS_CHECK_H

#include <stdio.h>

/// How many checks failed so far, in this test program.
extern int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/// Whether `first` and `second` are less than `tolerance` apart.
///
/// @param first      One value.
/// @param second     The other.
/// @param tolerance  The difference they must stay under.
/// @return True if they are closer than `tolerance`.
static inline bool near(const float first, const float second, const float tolerance) {
    return first - second < tolerance && second - first < tolerance;
}

/// Prints "all tests passed", or "FAILED" if any check failed.
///
/// @return main's exit code: 0 if every check passed, 1 if any failed.
static inline int check_report() {
    puts(failures ? "FAILED" : "all tests passed");
    return failures != 0;
}

#endif
