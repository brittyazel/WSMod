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

    // url_mapper: the default text is the Bezgelor rules; an empty section or an empty rule has none; malformed rules are refused
    static WSModUrlMapperOptions urls;
    CHECK(read_options("url_mapper", WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 9 && !strcmp(urls.rules[0].from, "http://static.wildstar-online.com/banners/") &&
        !strcmp(urls.rules[0].to, "http://bezgelor.com/banners/") &&
        !strcmp(urls.rules[4].from, "wildstar.patcher.ncsoft.com") && !strcmp(urls.rules[4].to, "bezgelor.com"));
    CHECK(read_options("url_mapper", "", read_url_mapper, &urls, err, sizeof err) && urls.rule_count == 0);
    CHECK(read_options("url_mapper", "replace =\nreplace_2 = ab -> x\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "ab"));
    CHECK(read_options("url_mapper", "replace_12 = abc -> xy\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "abc") && !strcmp(urls.rules[0].to, "xy"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = ab -> xyz\n", "line 2: replace: the new text is 3"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace_3 = no arrow\n", "line 2: replace_3: expected old text"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = -> x\n", "expected old text -> new text"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
