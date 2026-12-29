// test_cmdline.c - host unit tests of `src/utils/cmdline`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/cmdline.h"
#include <wchar.h>

/// The first-word reader and the switch test.
static void test_cmdline_words() {
    const wchar_t* word;
    size_t length;
    const wchar_t* rest = wsmod_cmdline_first_word(L"  \"C:\\a b\\x.exe\" /lang", &word, &length);
    CHECK(length == 12 && wcsncmp(word, L"C:\\a b\\x.exe", 12) == 0 && wcscmp(rest, L" /lang") == 0);
    rest = wsmod_cmdline_first_word(L"x.exe  /lang", &word, &length);
    CHECK(length == 5 && wcscmp(rest, L"  /lang") == 0);
    wsmod_cmdline_first_word(L"", &word, &length);
    CHECK(length == 0 && !wsmod_cmdline_is_switch(word, length));
    CHECK(wsmod_cmdline_is_switch(L"/a", 2) && wsmod_cmdline_is_switch(L"-a", 2) && wsmod_cmdline_is_switch(L"\x2013"
        L"a", 2));
    CHECK(!wsmod_cmdline_is_switch(L"a.exe", 5));
    CHECK(wcscmp(wsmod_cmdline_skip_space(L" \t x"), L"x") == 0);
}

/// Whether a line has the switch /auth with a word after it.
///
/// @param line      The command line.
/// @param expected  The word; empty for none after it.
/// @return True if so.
static bool finds(const wchar_t* line, const wchar_t* expected) {
    const wchar_t* word;
    size_t length;
    return wsmod_cmdline_find_switch(line, L"auth", &word, &length) && length == wcslen(expected) &&
        wcsncmp(word, expected, length) == 0;
}

/// A switch is found by its whole name, however it is written, with the word after it.
static void test_find_switch() {
    CHECK(finds(L"/auth a.example /authNc b", L"a.example"));
    CHECK(finds(L"/lang en  -AUTH  \"a.example\" x", L"a.example"));
    CHECK(finds(L"/lang en /auth", L"") && finds(L"\"/auth\" a", L"a") && finds(L"\x2013" L"auth a", L"a"));
    CHECK(wsmod_cmdline_find_switch(L"/auth a", L"auth", nullptr, nullptr));
    CHECK(!finds(L"/authNc b", L"b") && !finds(L"auth a", L"a") && !finds(L"", L"") && !finds(L"\"x /auth y\"", L"y"));
}

/// A word ends at the first whitespace outside quotes, and is known by its whole name.
static void test_words_as_switches() {
    const wchar_t* line = L"\"/au\"TH \"a \\\" b\"c d";
    const wchar_t* end = wsmod_cmdline_word_end(line);
    CHECK(end == line + 7 && wsmod_cmdline_is_switch_named(line, end, L"auth"));
    CHECK(!wsmod_cmdline_is_switch_named(line, end, L"authnc") && !wsmod_cmdline_is_switch_named(line, end, L"aut"));
    CHECK(wcscmp(wsmod_cmdline_word_end(end + 1), L" d") == 0 && wsmod_cmdline_word_end(L"")[0] == L'\0');
}

/// Whether hiding the secrets of `line` gives `expected`.
///
/// @param line      The command line.
/// @param expected  What is logged.
/// @return True if it does.
static bool hides(const wchar_t* line, const wchar_t* expected) {
    wchar_t out[128];
    wsmod_cmdline_hide_secrets(line, out, sizeof out / sizeof out[0]);
    return wcscmp(out, expected) == 0;
}

/// The words after /password and /authtoken are hidden however they and their switches are written; everything else is
/// copied as it is.
static void test_hide_secrets() {
    CHECK(hides(L"", L""));
    CHECK(hides(L"\"C:\\a b\\x.exe\"  /auth host\t/lang en ", L"\"C:\\a b\\x.exe\"  /auth host\t/lang en "));
    CHECK(hides(L"/auth host /password hunter2 /lang en", L"/auth host /password *** /lang en"));
    CHECK(hides(L"-PassWord  hunter2 \x2013" L"authtoken abc", L"-PassWord  *** \x2013" L"authtoken ***"));
    CHECK(hides(L"\x96" L"password hunter2", L"\x96" L"password ***"));
    CHECK(hides(L"\"/password\" \"two words\" /lang en", L"\"/password\" *** /lang en"));
    CHECK(hides(L"/password a\" b c\"d /lang en", L"/password *** /lang en"));
    CHECK(hides(L"/password \"a\\\" b\" /lang en", L"/password *** /lang en"));
    CHECK(hides(L"/password \"never closed /lang en", L"/password ***"));
    CHECK(hides(L"/password /authtoken abc", L"/password *** abc")); // the game takes "/authtoken" as the password
    CHECK(hides(L"/password", L"/password"));
    CHECK(hides(L"/passwords x password y /pass z", L"/passwords x password y /pass z"));
    wchar_t small[14];
    wsmod_cmdline_hide_secrets(L"/password hunter2", small, 14);
    CHECK(wcscmp(small, L"/password ***") == 0);
    wsmod_cmdline_hide_secrets(L"/lang english", small, 8);
    CHECK(wcscmp(small, L"/lang e") == 0);
}

/// Runs both tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_cmdline_words();
    test_find_switch();
    test_words_as_switches();
    test_hide_secrets();
    return check_report();
}
