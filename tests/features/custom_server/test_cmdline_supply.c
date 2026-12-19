// test_cmdline_supply.c - host unit tests of `custom_server`'s `cmdline_supply`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/custom_server/cmdline_supply.h"
#include <stdio.h>
#include <wchar.h>

/// Checks that supplying "/auth S /lang en" to `in` gives `expected`; if not, a test failure (printed and counted).
///
/// @param in        The command line.
/// @param expected  What it must become.
static void expect_supplied(const wchar_t* in, const wchar_t* expected) {
    wchar_t out[256];
    const bool ok = wsmod_cmdline_supply(in, L"/auth S /lang en", out, 256);
    if (!ok || wcscmp(out, expected) != 0) {
        printf("FAIL supply: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", in, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

/// Arguments are supplied only when the line has no /auth; extra arguments are kept.
static void test_cmdline_supply() {
    expect_supplied(L"/auth h /lang en", L"/auth h /lang en"); // the caller gave its own
    expect_supplied(L"-AUTH h", L"-AUTH h");
    expect_supplied(L"", L"/auth S /lang en");
    expect_supplied(L"   ", L"/auth S /lang en");
    expect_supplied(L"/foo bar", L"/auth S /lang en /foo bar");
    expect_supplied(L"/authNc x", L"/auth S /lang en /authNc x"); // only exactly /auth counts
    expect_supplied(L"/auth other /authNc other", L"/auth other /authNc other");
    expect_supplied(L"/lang fr /auth h", L"/lang fr /auth h"); // an /auth anywhere is the caller's own
    expect_supplied(L"/lang fr \"/AUTH\" h", L"/lang fr \"/AUTH\" h"); // quoted, any case
    expect_supplied(L"\x2013" L"auth h", L"\x2013" L"auth h"); // an en dash, as copied from a web page
    expect_supplied(L"\x2014" L"auth h", L"\x2014" L"auth h"); // an em dash
    expect_supplied(L"/lang fr x/auth", L"/auth S /lang en /lang fr x/auth"); // not a switch: inside a word
    expect_supplied(L"/foo \"\"", L"/auth S /lang en /foo \"\""); // an empty quoted word ends the scan cleanly
    wchar_t small[8];
    CHECK(!wsmod_cmdline_supply(L"", L"/auth S /lang en", small, 8));
    CHECK(!wsmod_cmdline_supply(L"/auth aaaaaaaaaaaa", L"/auth S", small, 8));
}

/// Runs test_cmdline_supply.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_cmdline_supply();
    return check_report();
}
