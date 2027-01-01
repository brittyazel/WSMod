// test_language.c - host unit tests of `custom_server`'s `language`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/custom_server/language.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static constexpr bool ONLY_FR[WSMOD_LANGUAGE_COUNT] = {false, false, true, false};
static constexpr bool EN_AND_FR[WSMOD_LANGUAGE_COUNT] = {true, false, true, false};
static constexpr bool DE_AND_FR[WSMOD_LANGUAGE_COUNT] = {false, true, true, false};
static constexpr bool NONE[WSMOD_LANGUAGE_COUNT] = {};

/// Checks which language a line is changed to; if it is another, a test failure (printed and counted).
///
/// @param line       The command line.
/// @param installed  The languages that are installed.
/// @param expected   The language, or nullptr for no change.
static void expect_instead(const wchar_t* line, const bool* installed, const char* expected) {
    const char* language = wsmod_language_instead(line, installed);
    const bool same = language && expected ? strcmp(language, expected) == 0 : language == expected;
    if (!same) {
        printf("FAIL instead: '%ls' -> %s (wanted %s)\n", line, language ? language : "none",
               expected ? expected : "none");
        failures++;
    }
}

/// Checks the line that asking for French makes; if it is another, a test failure (printed and counted).
///
/// @param line      The command line.
/// @param expected  What it must become.
static void expect_french(const wchar_t* line, const wchar_t* expected) {
    wchar_t out[128];
    const bool fits = wsmod_language_set(line, "fr", out, 128);
    if (!fits || wcscmp(out, expected) != 0) {
        printf("FAIL set: '%ls' -> '%ls' (wanted '%ls')\n", line, fits ? out : L"(failed)", expected);
        failures++;
    }
}

/// One that is missing gives way to one that is there; the game takes en for none and for one it does not know.
static void test_instead() {
    expect_instead(L"/auth S /lang en", ONLY_FR, "fr");
    expect_instead(L"/auth S /lang de", ONLY_FR, "fr");
    expect_instead(L"/auth S", ONLY_FR, "fr");
    expect_instead(L"/auth S /lang", ONLY_FR, "fr");
    expect_instead(L"/auth S /lang es", ONLY_FR, "fr");
    expect_instead(L"/auth S /lang de", EN_AND_FR, "en");
    expect_instead(L"/auth S /lang en", DE_AND_FR, "de");
}

/// One that is there stays, and with none installed there is nothing to change to.
static void test_stays() {
    expect_instead(L"/auth S /lang fr", ONLY_FR, nullptr);
    expect_instead(L"/auth S -LANG \"FR\"", ONLY_FR, nullptr);
    expect_instead(L"/auth S /lang fr /lang en", ONLY_FR, nullptr); // the game takes the first
    expect_instead(L"/auth S /lang fr", EN_AND_FR, nullptr);
    expect_instead(L"/auth S /lang es", EN_AND_FR, nullptr);
    expect_instead(L"/auth S", EN_AND_FR, nullptr);
    expect_instead(L"/auth S /lang en", NONE, nullptr);
}

/// Only the language changes, wherever it is.
static void test_set() {
    expect_french(L"/auth S /lang en /patcher P", L"/auth S /lang fr /patcher P");
    expect_french(L"/auth S -LANG  \"en\"  /x \"a  b\"", L"/auth S -LANG fr  /x \"a  b\"");
    expect_french(L"/auth S /lang en /lang de", L"/auth S /lang fr /lang de");
    expect_french(L"/auth S", L"/auth S /lang fr");
    expect_french(L"/auth S /lang", L"/auth S /lang fr");
    expect_french(L"/auth S /lang /NoSound", L"/auth S /lang fr /NoSound");
}

/// What does not fit is refused, to the character.
static void test_size() {
    wchar_t out[16];
    CHECK(wsmod_language_set(L"/lang english", "fr", out, 9) && wcscmp(out, L"/lang fr") == 0);
    CHECK(!wsmod_language_set(L"/lang english", "fr", out, 8));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_instead();
    test_stays();
    test_set();
    test_size();
    return check_report();
}
