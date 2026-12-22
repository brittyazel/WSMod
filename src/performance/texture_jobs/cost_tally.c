// cost_tally.c - counts and times of something that runs often (see cost_tally.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cost_tally.h"

/// Adds to the totals, and to the second's time, which starts again when the second is another one.
void wsmod_cost_tally_add(WSModCostTally* tally, const int64_t cost, const uint64_t second) {
    if (second != tally->second) {
        tally->second = second;
        tally->in_second = 0;
    }
    tally->count++;
    tally->total += cost;
    tally->in_second += cost;
    if (cost > tally->worst) {
        tally->worst = cost;
    }
    if (tally->in_second > tally->worst_second) {
        tally->worst_second = tally->in_second;
    }
}

/// Copies the tally, then clears all but the second under way.
WSModCostTally wsmod_cost_tally_take(WSModCostTally* tally) {
    const WSModCostTally taken = *tally;
    const WSModCostTally next = {.second = taken.second, .in_second = taken.in_second};
    *tally = next;
    return taken;
}
