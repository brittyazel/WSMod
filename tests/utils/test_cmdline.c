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
    CHECK(length == 12 && !wcsncmp(word, L"C:\\a b\\x.exe", 12) && !wcscmp(rest, L" /lang"));
    rest = wsmod_cmdline_first_word(L"x.exe  /lang", &word, &length);
    CHECK(length == 5 && !wcscmp(rest, L"  /lang"));
    wsmod_cmdline_first_word(L"", &word, &length);
    CHECK(length == 0 && !wsmod_cmdline_is_switch(word, length));
    CHECK(wsmod_cmdline_is_switch(L"/a", 2) && wsmod_cmdline_is_switch(L"-a", 2) && wsmod_cmdline_is_switch(L"\x2013"
        L"a", 2));
    CHECK(!wsmod_cmdline_is_switch(L"a.exe", 5));
    CHECK(!wcscmp(wsmod_cmdline_skip_space(L" \t x"), L"x"));
}

/// Runs test_cmdline_words.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_cmdline_words();
    return check_report();
}
