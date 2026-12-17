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

/// Whether `a` and `b` are less than `tolerance` apart.
static inline bool near(const float a, const float b, const float tolerance) {
    return a - b < tolerance && b - a < tolerance;
}

/// Prints whether every check passed, and returns main's exit code: 0 if they did.
static inline int check_report() {
    puts(failures ? "FAILED" : "all tests passed");
    return failures != 0;
}

#endif
