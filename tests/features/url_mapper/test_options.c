// test_options.c - host unit tests of `url_mapper`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/url_mapper/options.h"
#include <string.h>

OPTIONS_READER(read_url_mapper, WSModUrlMapperOptions, wsmod_url_mapper_options_read)

/// Runs the checks every feature's options get (the default text sets rules, so it is not compared with the defaults),
/// the default and numbered rules, and malformed rules refused.
static void test_options() {
    char err[256];
    check_options("url_mapper", WSMOD_URL_MAPPER_KEYS, WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper,
                  sizeof(WSModUrlMapperOptions), true);

    // url_mapper: the default text is the rules for the player's server; an empty section or an empty rule has none;
    // malformed rules are refused
    static WSModUrlMapperOptions urls;
    CHECK(read_options("url_mapper", WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 9 && !strcmp(urls.rules[0].from, "http://static.wildstar-online.com/banners/") &&
        !strcmp(urls.rules[0].to, "http://{server}/banners/") &&
        !strcmp(urls.rules[4].from, "wildstar.patcher.ncsoft.com") && !strcmp(urls.rules[4].to, "{server}"));
    CHECK(read_options("url_mapper", "", read_url_mapper, &urls, err, sizeof err) && urls.rule_count == 0);
    CHECK(read_options("url_mapper", "replace =\nreplace_2 = ab -> x\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "ab"));
    CHECK(read_options("url_mapper", "replace_12 = abc -> xy\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "abc") && !strcmp(urls.rules[0].to, "xy"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = ab -> xyz\n", "line 2: replace: the new text is 3"));
    // {server} counts as the shortest that can stand for it, which is a letter longer
    CHECK(read_options("url_mapper", "replace = 127.0.0.1 -> {server}\n", read_url_mapper, &urls, err, sizeof err));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = 12345678 -> {server}\n",
                  "line 2: replace: the new text is 9"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace_3 = no arrow\n", "line 2: replace_3: expected old text"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = -> x\n", "expected old text -> new text"));
}

/// Whether the server in a command line is `expected`.
///
/// @param line      The command line.
/// @param expected  The server; empty for none.
/// @return True if so.
static bool server_is(const wchar_t* line, const char* expected) {
    char server[32];
    return wsmod_url_mapper_server(line, server, sizeof server) == (expected[0] != '\0') && !strcmp(server, expected);
}

/// The server is what follows /auth, without a port; what cannot stand in an address is none.
static void test_server() {
    CHECK(server_is(L"/auth a-b_1.example /authNc b.example", "a-b_1.example"));
    CHECK(server_is(L"/lang en /AUTH a.example:6600", "a.example") && server_is(L"/auth 10.0.0.7", "10.0.0.7"));
    CHECK(server_is(L"", "") && server_is(L"/auth", "") && server_is(L"/authNc b.example", ""));
    CHECK(server_is(L"/auth ::1", "") && server_is(L"/auth fe80::1", "") && server_is(L"/auth a.example:x", ""));
    CHECK(server_is(L"/auth a/b", "") && server_is(L"/auth \x00e4.example", "") && server_is(L"/auth \"a b\"", ""));
    CHECK(server_is(L"/auth abcdefghijklmnopqrstuvwxyz012345", "")); // does not fit: none, not a part of it
}

/// The server stands in each rule it fits in; where it does not, or there is none, the player's own computer does.
/// Rules without {server} stay as they are.
static void test_fill() {
    static constexpr char RULES[] =
            "replace = http://old.example/a/ -> http://{server}/a/\nreplace_2 = 0123456789 -> {server}\n"
            "replace_3 = abcdef -> xyz\nreplace_4 = 0123456789012345678901 -> {server}+{server}\n";
    char err[256];
    static WSModUrlMapperOptions urls;
    CHECK(read_options("url_mapper", RULES, read_url_mapper, &urls, err, sizeof err) && urls.rule_count == 4);
    CHECK(wsmod_url_mapper_fill(&urls, "new.example") == 2); // 11 characters: as long as old.example
    CHECK(!strcmp(urls.rules[0].to, "http://new.example/a/") && !strcmp(urls.rules[1].to, "127.0.0.1"));
    CHECK(!strcmp(urls.rules[2].to, "xyz") && !strcmp(urls.rules[3].to, "127.0.0.1+127.0.0.1"));
    CHECK(read_options("url_mapper", RULES, read_url_mapper, &urls, err, sizeof err));
    CHECK(wsmod_url_mapper_fill(&urls, "") == 3 && !strcmp(urls.rules[0].to, "http://127.0.0.1/a/"));
    CHECK(read_options("url_mapper", RULES, read_url_mapper, &urls, err, sizeof err));
    CHECK(wsmod_url_mapper_fill(&urls, "a.io") == 0 && !strcmp(urls.rules[3].to, "a.io+a.io"));
    // Bezgelor's players keep what they had
    CHECK(read_options("url_mapper", WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper, &urls, err, sizeof err));
    CHECK(wsmod_url_mapper_fill(&urls, "bezgelor.com") == 0);
    CHECK(!strcmp(urls.rules[1].to, "http://bezgelor.com/errors.php") && !strcmp(urls.rules[3].to, "bezgelor.com"));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_server();
    test_fill();
    return check_report();
}
