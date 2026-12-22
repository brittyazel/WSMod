// test_cost_tally.c - host unit tests of `texture_jobs`' `cost_tally`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/texture_jobs/cost_tally.h"

/// The totals, the worst one and the worst second, over seconds that follow each other, leave gaps and come round.
static void test_add() {
    WSModCostTally tally = {};
    wsmod_cost_tally_add(&tally, 5, 100);
    wsmod_cost_tally_add(&tally, 7, 100); // second 100: 12
    wsmod_cost_tally_add(&tally, 9, 101); // second 101: 9, though the longest one
    wsmod_cost_tally_add(&tally, 1, 105);
    CHECK(tally.count == 4 && tally.total == 22);
    CHECK(tally.worst == 9);
    CHECK(tally.worst_second == 12);
}

/// Taking gives what was held and starts again, but a second split by it still counts whole.
static void test_take() {
    WSModCostTally tally = {};
    wsmod_cost_tally_add(&tally, 30, 7);
    wsmod_cost_tally_add(&tally, 4, 8);
    const WSModCostTally first = wsmod_cost_tally_take(&tally);
    CHECK(first.count == 2 && first.total == 34 && first.worst == 30 && first.worst_second == 30);
    CHECK(tally.count == 0 && tally.total == 0 && tally.worst == 0 && tally.worst_second == 0);
    wsmod_cost_tally_add(&tally, 6, 8);
    const WSModCostTally second = wsmod_cost_tally_take(&tally);
    CHECK(second.count == 1 && second.total == 6 && second.worst == 6);
    CHECK(second.worst_second == 10); // 4 before the take, 6 after
}

/// Runs both tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_add();
    test_take();
    return check_report();
}
