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

static constexpr wchar_t SETTINGS[] = L"/auth S /authNc N /lang en /patcher P /SettingsKey K /realmDataCenterId 9";

/// Checks that a typed line and the settings' arguments give `expected`, and that the game would start with it; if not,
/// a test failure (printed and counted).
///
/// @param in        The typed line.
/// @param wanted    The settings' arguments.
/// @param expected  What the line must become.
static void expect_from(const wchar_t* in, const wchar_t* wanted, const wchar_t* expected) {
    wchar_t out[256];
    const bool ok = wsmod_cmdline_supply(in, wanted, out, 256);
    const bool starts = ok && (wcsncmp(out, L"/auth ", 6) == 0 || wcsncmp(out, L"-auth ", 6) == 0) && out[6] != L'\0';
    if (!starts || wcscmp(out, expected) != 0) {
        printf("FAIL supply: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", in, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

/// The same with SETTINGS.
///
/// @param in        The typed line.
/// @param expected  What it must become.
static void expect_supplied(const wchar_t* in, const wchar_t* expected) {
    expect_from(in, SETTINGS, expected);
}

/// Without a typed server the settings' is used, and what is typed comes in place of the settings' own.
static void test_settings_server() {
    expect_supplied(L"", SETTINGS);
    expect_supplied(L"   ", SETTINGS);
    expect_supplied(L"/lang fr", L"/auth S /authNc N /patcher P /SettingsKey K /realmDataCenterId 9 /lang fr");
    expect_supplied(L"-LANG fr", L"/auth S /authNc N /patcher P /SettingsKey K /realmDataCenterId 9 -LANG fr");
    expect_supplied(L"/realmDataCenterId 7",
                    L"/auth S /authNc N /lang en /patcher P /SettingsKey K /realmDataCenterId 7");
    expect_supplied(L"/authNc x", L"/auth S /lang en /patcher P /SettingsKey K /realmDataCenterId 9 /authNc x");
    expect_supplied(L"/lang fr x/auth", // not a switch: inside a word
                    L"/auth S /authNc N /patcher P /SettingsKey K /realmDataCenterId 9 /lang fr x/auth");
    expect_supplied(L"/password \"a  b\"  /NoSound ", // as it is typed
                    L"/auth S /authNc N /lang en /patcher P /SettingsKey K /realmDataCenterId 9 "
                    L"/password \"a  b\"  /NoSound");
}

/// An /auth with nothing behind it names no server.
static void test_no_server() {
    expect_supplied(L"/auth", SETTINGS);
    expect_supplied(L"/auth \"\"", SETTINGS);
    CHECK(!wsmod_cmdline_names_server(L"/auth") && !wsmod_cmdline_names_server(L"/lang en /auth \"\""));
    CHECK(!wsmod_cmdline_names_server(L"") && !wsmod_cmdline_names_server(L"/authNc x"));
    CHECK(wsmod_cmdline_names_server(L"\"a b.exe\" /lang en /AUTH h"));
}

/// A typed server comes first wherever it was, the other two follow it and not the settings, and the rest is filled in.
static void test_typed_server() {
    const wchar_t* complete = L"/auth h /authNc x /lang fr /patcher y /SettingsKey Z /realmDataCenterId 7";
    expect_supplied(complete, complete);
    expect_supplied(L"/auth h", L"/auth h /authNc h /patcher h /lang en /SettingsKey K /realmDataCenterId 9");
    expect_supplied(L"-AUTH h", L"/auth h /authNc h /patcher h /lang en /SettingsKey K /realmDataCenterId 9");
    expect_supplied(L"/auth h /authNc x /patcher y",
                    L"/auth h /lang en /SettingsKey K /realmDataCenterId 9 /authNc x /patcher y");
    expect_supplied(L"/lang fr /auth h /NoSound",
                    L"/auth h /authNc h /patcher h /SettingsKey K /realmDataCenterId 9 /lang fr /NoSound");
    expect_supplied(L"/lang fr \"/AUTH\" \"h\"",
                    L"/auth \"h\" /authNc \"h\" /patcher \"h\" /SettingsKey K /realmDataCenterId 9 /lang fr");
}

/// The game takes no Unicode dash for a switch, as a line copied from a web page has them.
static void test_dashes() {
    expect_supplied(L"\x2013" L"auth h \x2014" L"lang fr \"\x2013" L"NoSound\" a\x2013" L"b",
                    L"/auth h /authNc h /patcher h /SettingsKey K /realmDataCenterId 9 -lang fr \"-NoSound\" a\x2013"
                    L"b");
}

/// The settings' line may have more than the six switches, by custom_args: they fill in like the others.
static void test_custom_args() {
    expect_from(L"", L"-auth c  /NoSound", L"-auth c  /NoSound");
    expect_from(L"/lang fr", L"/auth c /NoSound /lang de /logDir \"a b\" c",
                L"/auth c /NoSound /logDir \"a b\" c /lang fr");
    expect_from(L"/auth h", L"/auth c /NoSound", L"/auth h /authNc h /patcher h /NoSound");
}

/// What does not fit is refused, to the character.
static void test_size() {
    wchar_t out[32];
    CHECK(wsmod_cmdline_supply(L"", L"/auth S", out, 8) && !wsmod_cmdline_supply(L"", L"/auth S", out, 7));
    CHECK(wsmod_cmdline_supply(L"/x", L"/auth S", out, 11) && wcscmp(out, L"/auth S /x") == 0);
    CHECK(!wsmod_cmdline_supply(L"/x", L"/auth S", out, 10));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_settings_server();
    test_no_server();
    test_typed_server();
    test_dashes();
    test_custom_args();
    test_size();
    return check_report();
}
