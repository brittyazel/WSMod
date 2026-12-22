// cost_tally - how often something ran and what it cost: in all, at worst, and in the worst second
//
// For debug_log_counts. Plain values: the caller keeps two threads from using one tally at once.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_COST_TALLY_H
#define WSMOD_TEXTURE_JOBS_COST_TALLY_H

#include <stdint.h>

/// A tally; all zeros is an empty one. Times are in the caller's unit.
typedef struct {
    uint32_t count;
    int64_t total;
    int64_t worst; ///< The longest one.
    int64_t worst_second; ///< The most in one second, added up.
    uint64_t second; ///< The second the last one was in,
    int64_t in_second; ///< and that second's time so far.
} WSModCostTally;

/// Call each time the thing has run.
///
/// @param tally   The tally.
/// @param cost    How long it took.
/// @param second  Which second it ended in, from any start that stays the same.
void wsmod_cost_tally_add(WSModCostTally* tally, int64_t cost, uint64_t second);

/// Call to read a tally and start it again. A second under way goes on counting in the next one.
///
/// @param tally  The tally.
/// @return What it held.
[[nodiscard]] WSModCostTally wsmod_cost_tally_take(WSModCostTally* tally);

#endif
