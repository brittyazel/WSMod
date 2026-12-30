// test_lock_cost.c - host unit tests of `parallel_draws`' `lock_cost`: counting what a lock costs, and reading it
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/lock_cost.h"

/// Each count goes where it belongs, and reading them starts them again.
static void counted_and_taken() {
    WSModLockCounts counts = {};
    wsmod_lock_counts_took(&counts, true);
    wsmod_lock_counts_took(&counts, false);
    wsmod_lock_counts_took(&counts, false);
    wsmod_lock_counts_waited(&counts, 30);
    wsmod_lock_counts_waited(&counts, 12);
    const WSModLockCost cost = wsmod_lock_counts_take(&counts);
    CHECK(cost.taken == 1);
    CHECK(cost.shared == 2);
    CHECK(cost.waited == 2);
    CHECK(cost.wait_ticks == 42);
    const WSModLockCost again = wsmod_lock_counts_take(&counts);
    CHECK(again.taken == 0 && again.shared == 0 && again.waited == 0 && again.wait_ticks == 0);
}

/// Every field is added to its own.
static void added() {
    WSModLockCost sum = {.taken = 1, .shared = 2, .waited = 3, .wait_ticks = 4};
    const WSModLockCost more = {.taken = 10, .shared = 20, .waited = 30, .wait_ticks = 40};
    wsmod_lock_cost_add(&sum, &more);
    CHECK(sum.taken == 11 && sum.shared == 22 && sum.waited == 33 && sum.wait_ticks == 44);
}

/// Runs them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    counted_and_taken();
    added();
    return check_report();
}
