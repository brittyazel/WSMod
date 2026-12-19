// test_number_list.c - host unit tests of `packet_log`'s `number_list`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/packet_log/number_list.h"
#include <stdio.h>
#include <string.h>

/// Lists of message numbers, decimal and hex, and the mistakes refused.
static void test_number_list() {
    WSModNumberList list;
    char err[160];
    CHECK(wsmod_number_list_parse(nullptr, &list, err, sizeof err) && list.count == 0);
    CHECK(wsmod_number_list_parse("", &list, err, sizeof err) && list.count == 0);
    CHECK(wsmod_number_list_parse(" 0x111 , 0x98B,2 ", &list, err, sizeof err) && list.count == 3);
    CHECK(wsmod_number_list_contains(&list, 0x111) && wsmod_number_list_contains(&list, 0x98b) &&
        wsmod_number_list_contains(&list, 2) && !wsmod_number_list_contains(&list, 3));
    CHECK(wsmod_number_list_parse("0xffff", &list, err, sizeof err) && wsmod_number_list_contains(&list, 0xffff));
    CHECK(!wsmod_number_list_parse("0x10000", &list, err, sizeof err) && err[0]);
    CHECK(!wsmod_number_list_parse("-1", &list, err, sizeof err));
    CHECK(wsmod_number_list_parse("0111", &list, err, sizeof err) && wsmod_number_list_contains(&list, 111));
    CHECK(!wsmod_number_list_parse("abc", &list, err, sizeof err));
    CHECK(!wsmod_number_list_parse("1,,2", &list, err, sizeof err));
    CHECK(!wsmod_number_list_parse("1,", &list, err, sizeof err) || list.count == 1); // a trailing comma is harmless
    CHECK(!wsmod_number_list_parse("123456789012345678", &list, err, sizeof err));
    char many[400] = "";
    for (int i = 0; i < 65; i++) {
        char one[8];
        snprintf(one, sizeof one, "%d,", i);
        strcat(many, one);
    }
    CHECK(!wsmod_number_list_parse(many, &list, err, sizeof err));
}

/// Runs test_number_list.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_number_list();
    return check_report();
}
