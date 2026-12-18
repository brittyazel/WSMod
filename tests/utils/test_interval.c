// test_interval.c - host unit tests of utils' interval
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/interval.h"

static void test_interval() {
    WSModInterval interval = {};
    uint64_t elapsed = 0;
    CHECK(!wsmod_interval_due(&interval, 0, 10000, &elapsed)); // the first call starts it, at 0 too
    CHECK(!wsmod_interval_due(&interval, 9999, 10000, &elapsed));
    CHECK(wsmod_interval_due(&interval, 10000, 10000, &elapsed) && elapsed == 10000);
    CHECK(!wsmod_interval_due(&interval, 15000, 10000, &elapsed)); // the next began at 10000
    CHECK(wsmod_interval_due(&interval, 20500, 10000, &elapsed) && elapsed == 10500);
    CHECK(!wsmod_interval_due(&interval, 100, 10000, &elapsed)); // the clock went back: starts again
    CHECK(wsmod_interval_due(&interval, 10100, 10000, nullptr)); // without the time passed
}

int main() {
    test_interval();
    return check_report();
}
