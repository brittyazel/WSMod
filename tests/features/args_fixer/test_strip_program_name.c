// test_strip_program_name.c - host unit tests of the `args_fixer` rule `strip_program_name`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/args_fixer/strip_program_name.h"
#include <stdio.h>
#include <wchar.h>

/// Checks that removing the program name from `original` gives `expected`; if not, a test failure (printed and
/// counted).
///
/// @param original  The command line.
/// @param expected  What it must become.
static void expect_stripped(const wchar_t* original, const wchar_t* expected) {
    wchar_t out[256];
    const bool ok = wsmod_strip_program_name(original, out, 256);
    if (!ok || wcscmp(out, expected) != 0) {
        printf("FAIL strip: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", original, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

/// The program name is dropped, a line that starts with a switch is kept, and the too-small-buffer case.
static void test_args_fixer() {
    expect_stripped(L"/auth h /lang en", L"/auth h /lang en"); // retail form: unchanged
    expect_stripped(L"-AUTH h", L"-AUTH h");
    expect_stripped(L"/lang fr", L"/lang fr"); // a switch first is not a program name
    expect_stripped(L"WildStar64.exe", L"");
    expect_stripped(L"\"C:\\Program Files (x86)\\WildStar\\Client64\\WildStar64.exe\"", L"");
    expect_stripped(L"  \"C:\\a b\\x.exe\"   ", L"");
    expect_stripped(L"WildStar64.exe /auth other /authNc other", L"/auth other /authNc other");
    expect_stripped(L"WildStar64.exe   /auth other", L"/auth other");
    expect_stripped(L"\"C:\\a b\\x.exe\" /lang fr", L"/lang fr");
    expect_stripped(L"", L"");
    wchar_t small[8];
    CHECK(!wsmod_strip_program_name(L"x.exe /auth aaaaaaaaaaaa", small, 8));
}

/// Runs test_args_fixer.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_args_fixer();
    return check_report();
}
