// test_ini.c - host unit tests of `src/utils/ini`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/ini.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// Sections and keys are found, comments and blank lines are ignored, and every kind of mistake rejects the whole
/// document with a message that names the line.
static void test_ini() {
    WSModIni ini;
    char err[160];
    unsigned line = 0;

    const char* good =
        "# top comment\n\n[alpha]\nname = one  # trailing comment\nempty =\n\n[beta_2]\nname = two\r\nflag = Yes\n";
    CHECK(wsmod_ini_parse(good, &ini, err, sizeof err));
    const WSModIniSection alpha = {.ini = &ini, .name = "alpha"};
    const WSModIniSection beta = {.ini = &ini, .name = "beta_2"};
    const WSModIniSection absent = {.ini = &ini, .name = "nope"};
    CHECK(strcmp(wsmod_ini_section_get(&alpha, "name", &line), "one") == 0 && line == 4);
    CHECK(strcmp(wsmod_ini_section_get(&beta, "name", nullptr), "two") == 0); // a CRLF file works too
    CHECK(strcmp(wsmod_ini_section_get(&alpha, "empty", nullptr), "") == 0); // set, but to nothing
    CHECK(!wsmod_ini_section_get(&alpha, "missing", nullptr) && !wsmod_ini_section_get(&absent, "name", nullptr));
    CHECK(wsmod_ini_section_usable(&alpha));

    // yes/no values: unset leaves the caller's default alone
    bool flag = false;
    CHECK(wsmod_ini_section_flag(&beta, "flag", &flag, err, sizeof err) && flag);
    flag = false;
    CHECK(wsmod_ini_section_flag(&beta, "missing", &flag, err, sizeof err) && !flag);
    flag = true;
    CHECK(wsmod_ini_section_flag(&alpha, "missing", &flag, err, sizeof err) && flag);
    CHECK(!wsmod_ini_section_flag(&alpha, "name", &flag, err, sizeof err) && strstr(err, "line 4") &&
        strstr(err, "expected yes or no"));

    // whole numbers: unset leaves the default; out-of-range, signs, spaces, and trailing text are rejected
    WSModIni nums_ini;
    CHECK(wsmod_ini_parse(
        "[n]\nok = 2500\nlow = 5\nhigh = 700000\nneg = -3\ntext = 12ab\nblank =\nbig = 99999999999999999999\n",
        &nums_ini, err, sizeof err));
    const WSModIniSection nums = {.ini = &nums_ini, .name = "n"};
    uint32_t number = 7;
    CHECK(wsmod_ini_section_uint(&nums, "ok", 1000, 600000, &number, err, sizeof err) && number == 2500);
    number = 7;
    CHECK(wsmod_ini_section_uint(&nums, "missing", 1000, 600000, &number, err, sizeof err) && number == 7);
    CHECK(!wsmod_ini_section_uint(&nums, "low", 1000, 600000, &number, err, sizeof err) && strstr(err, "line 3") &&
        strstr(err, "expected a number from 1000 to 600000: 5") && number == 7);
    CHECK(!wsmod_ini_section_uint(&nums, "high", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "neg", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "text", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "blank", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "big", 1000, 600000, &number, err, sizeof err));
    wsmod_ini_free(&nums_ini);

    // auto or a whole number: unset leaves both; auto in any letter case; a number clears automatic
    WSModIni auto_ini;
    CHECK(wsmod_ini_parse("[a]\nauto = Auto\nnumber = 3\nhigh = 9\ntext = some\n", &auto_ini, err, sizeof err));
    const WSModIniSection autos = {.ini = &auto_ini, .name = "a"};
    bool automatic = false;
    number = 7;
    CHECK(wsmod_ini_section_uint_or_auto(&autos, "missing", 0, 7, &automatic, &number, err, sizeof err) &&
        !automatic && number == 7);
    CHECK(wsmod_ini_section_uint_or_auto(&autos, "auto", 0, 7, &automatic, &number, err, sizeof err) && automatic &&
        number == 7);
    CHECK(wsmod_ini_section_uint_or_auto(&autos, "number", 0, 7, &automatic, &number, err, sizeof err) &&
        !automatic && number == 3);
    CHECK(!wsmod_ini_section_uint_or_auto(&autos, "high", 0, 7, &automatic, &number, err, sizeof err) &&
        strstr(err, "line 4") && strstr(err, "expected auto or a number from 0 to 7: 9"));
    CHECK(!wsmod_ini_section_uint_or_auto(&autos, "text", 0, 7, &automatic, &number, err, sizeof err));
    wsmod_ini_free(&auto_ini);

    // typo detection: unknown keys and unknown sections, but `enabled` is always known
    const char* known[] = {"name", "empty", nullptr};
    CHECK(!wsmod_ini_section_unknown_key(&alpha, known, nullptr));
    CHECK(strcmp(wsmod_ini_section_unknown_key(&beta, known, &line), "flag") == 0 && line == 9);
    const char* sections[] = {"alpha", nullptr};
    CHECK(strcmp(wsmod_ini_unknown_section(&ini, sections, &line), "beta_2") == 0 && line == 8);
    const char* both[] = {"alpha", "beta_2", nullptr};
    CHECK(!wsmod_ini_unknown_section(&ini, both, nullptr));
    wsmod_ini_free(&ini);
    wsmod_ini_free(&ini); // freeing twice is harmless

    CHECK(wsmod_ini_parse("[a]\nenabled = no\nx = 1\n", &ini, err, sizeof err));
    const WSModIniSection section = {.ini = &ini, .name = "a"};
    const char* only_x[] = {"x", nullptr};
    CHECK(!wsmod_ini_section_unknown_key(&section, only_x, nullptr)); // `enabled` is not a typo
    // no keys known: x is unknown
    CHECK(strcmp(wsmod_ini_section_unknown_key(&section, nullptr, &line), "x") == 0 && line == 3);
    wsmod_ini_free(&ini);

    // an empty document and one with only comments are fine
    CHECK(wsmod_ini_parse("", &ini, err, sizeof err) && ini.count == 0);
    wsmod_ini_free(&ini);
    CHECK(wsmod_ini_parse("# only a comment\n", &ini, err, sizeof err) && ini.count == 0);
    wsmod_ini_free(&ini);

    // a settings file that could not be used has no document: nothing is found, and it says so
    const WSModIniSection unusable = {.ini = nullptr, .name = "alpha"};
    CHECK(!wsmod_ini_section_usable(&unusable) && !wsmod_ini_section_get(&unusable, "name", nullptr));
    CHECK(!wsmod_ini_section_unknown_key(&unusable, known, nullptr));

    const struct {
        const char* text;
        const char* message;
    } bad[] = {
            {.text = "name = x\n", .message = "line 1: setting outside any [section]"},
            {.text = "[a]\nno equals sign\n", .message = "line 2: expected key = value"},
            {.text = "[a\nk = 1\n", .message = "line 1: bad section header"},
            {.text = "[a] junk\nk = 1\n", .message = "line 1: bad section header"},
            {.text = "[]\nk = 1\n", .message = "line 1: bad section name"},
            {.text = "[bad name]\nk = 1\n", .message = "line 1: bad section name"},
            {.text = "[a]\n = 1\n", .message = "line 2: missing key"},
            {.text = "[a]\nk = 1\nk = 2\n", .message = "line 3: key given twice"},
            {.text = "[a]\nk = 1\n[b]\nk = 2\n[a]\nk = 3\n", .message = "line 6: key given twice"},
            // a section may be reopened, a key may not repeat
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!wsmod_ini_parse(bad[i].text, &ini, err, sizeof err));
        CHECK(strstr(err, bad[i].message) != nullptr);
        CHECK(ini.text == nullptr && ini.count == 0); // nothing is left to free
    }

    // the same key in two different sections is fine
    CHECK(wsmod_ini_parse("[a]\nk = 1\n[b]\nk = 2\n", &ini, err, sizeof err));
    const WSModIniSection sa = {.ini = &ini, .name = "a"};
    const WSModIniSection sb = {.ini = &ini, .name = "b"};
    CHECK(strcmp(wsmod_ini_section_get(&sa, "k", nullptr), "1") == 0 &&
        strcmp(wsmod_ini_section_get(&sb, "k", nullptr), "2") == 0);
    wsmod_ini_free(&ini);

    // capacity: one more than fits is refused, not silently dropped
    char big[8192] = "[a]\n";
    for (int i = 0; i <= WSMOD_INI_MAX_ENTRIES; i++) {
        char entry[32];
        snprintf(entry, sizeof entry, "k%d = 1\n", i);
        strcat(big, entry);
    }
    CHECK(!wsmod_ini_parse(big, &ini, err, sizeof err) && strstr(err, "too many settings"));
}

/// A section with a first document looks there before its own, and names the file in messages
static void test_first() {
    WSModIni settings;
    WSModIni diagnostics;
    char err[160];
    CHECK(wsmod_ini_parse("[a]\nx = 1\ny = 2\nflag = yes\n", &settings, err, sizeof err));
    CHECK(wsmod_ini_parse("[a]\ny = 3\nflag = maybe\n", &diagnostics, err, sizeof err));
    diagnostics.name = "diagnostics.ini";
    const WSModIniSection both = {.ini = &settings, .name = "a", .first = &diagnostics};
    unsigned line = 0;
    CHECK(strcmp(wsmod_ini_section_get(&both, "x", nullptr), "1") == 0); // only in the second
    CHECK(strcmp(wsmod_ini_section_get(&both, "y", &line), "3") == 0 && line == 2); // the first wins
    bool flag = false;
    CHECK(!wsmod_ini_section_flag(&both, "flag", &flag, err, sizeof err));
    CHECK(strstr(err, "diagnostics.ini line 3: flag: expected yes or no: maybe") != nullptr);
    // with no first document, or an unusable second, each still answers from what it has
    const WSModIniSection only = {.ini = &settings, .name = "a"};
    CHECK(strcmp(wsmod_ini_section_get(&only, "y", nullptr), "2") == 0);
    const WSModIniSection first_only = {.ini = nullptr, .name = "a", .first = &diagnostics};
    CHECK(!wsmod_ini_section_usable(&first_only) && strcmp(wsmod_ini_section_get(&first_only, "y", nullptr), "3") == 0);
    wsmod_ini_free(&settings);
    wsmod_ini_free(&diagnostics);
}

/// Runs test_ini and test_first.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_ini();
    test_first();
    return check_report();
}
