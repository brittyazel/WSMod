// test_object_ids.c - host unit tests of `frame_probe`'s `object_ids`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/frame_probe/object_ids.h"
#include <stdint.h>

/// Numbers in creation order, lookups, an address reused by a new object, nullptr, a full table.
static void test_object_ids() {
    static WSModObjectIds table; // large: static, and so already zeroed
    // only their addresses are used
    constexpr int first = 0;
    constexpr int second = 0;
    constexpr int third = 0;
    CHECK(wsmod_object_ids_add(&table, &first) == 1);
    CHECK(wsmod_object_ids_add(&table, &second) == 2);
    CHECK(wsmod_object_ids_find(&table, &first) == 1);
    CHECK(wsmod_object_ids_find(&table, &second) == 2);
    CHECK(wsmod_object_ids_find(&table, &third) == 0);
    CHECK(wsmod_object_ids_find(&table, nullptr) == 0);
    CHECK(wsmod_object_ids_add(&table, nullptr) == 0);
    CHECK(wsmod_object_ids_add(&table, &first) == 3); // the address was reused: it gets a new number
    CHECK(wsmod_object_ids_find(&table, &first) == 3);
    CHECK(table.count == 2);

    // fill to the limit (three quarters), then a new address is refused and old ones are still found
    static char many[WSMOD_OBJECT_IDS_CAPACITY];
    uint32_t added = 0;
    for (uint32_t i = 0; i < WSMOD_OBJECT_IDS_CAPACITY; i++) {
        if (wsmod_object_ids_add(&table, &many[i]) != 0) {
            added++;
        }
    }
    CHECK(table.count == WSMOD_OBJECT_IDS_CAPACITY / 4 * 3);
    CHECK(added == WSMOD_OBJECT_IDS_CAPACITY / 4 * 3 - 2);
    CHECK(wsmod_object_ids_find(&table, &second) == 2);
    CHECK(wsmod_object_ids_find(&table, &many[0]) != 0);
    CHECK(wsmod_object_ids_find(&table, &many[WSMOD_OBJECT_IDS_CAPACITY - 1]) == 0);
}

/// Runs test_object_ids.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_object_ids();
    return check_report();
}
