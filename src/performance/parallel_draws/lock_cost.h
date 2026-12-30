// lock_cost - what a lock that recording threads share cost them, for debug_log_cost
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_LOCK_COST_H
#define WSMOD_PARALLEL_DRAWS_LOCK_COST_H

#include <stdatomic.h>
#include <stdint.h>

/// A lock's cost since it was last read.
typedef struct {
    uint64_t taken; ///< Times a thread took it alone (exclusive).
    uint64_t shared; ///< Times a thread took it shared, alongside others (for a lock that can be).
    uint64_t waited; ///< Times it was held by another thread, so the taker waited.
    int64_t wait_ticks; ///< Performance-counter ticks spent waiting, summed over the threads.
} WSModLockCost;

/// The same while it is counted, by any thread. All zero to start with.
typedef struct {
    atomic_ullong taken;
    atomic_ullong shared;
    atomic_ullong waited;
    atomic_llong wait_ticks;
} WSModLockCounts;

/// Call when a thread has taken the lock.
///
/// @param counts     The lock's counts.
/// @param exclusive  True if it took it alone, false if shared.
void wsmod_lock_counts_took(WSModLockCounts* counts, bool exclusive);

/// Call when a thread had to wait for it.
///
/// @param counts  The lock's counts.
/// @param ticks   How long, in performance-counter ticks.
void wsmod_lock_counts_waited(WSModLockCounts* counts, int64_t ticks);

/// Call to read the counts and start them again.
///
/// @param counts  The lock's counts.
/// @return What they were.
[[nodiscard]] WSModLockCost wsmod_lock_counts_take(WSModLockCounts* counts);

/// Call to add one cost to another.
///
/// @param sum   Added to.
/// @param more  What to add.
void wsmod_lock_cost_add(WSModLockCost* sum, const WSModLockCost* more);

#endif
