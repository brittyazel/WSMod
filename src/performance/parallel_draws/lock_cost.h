// lock_cost - what a lock that recording threads share cost them, for debug_log_cost
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_LOCK_COST_H
#define WSMOD_PARALLEL_DRAWS_LOCK_COST_H

#include <stdint.h>

/// A lock's cost since it was last read.
typedef struct {
    uint64_t taken; ///< Times a thread took it alone (exclusive).
    uint64_t shared; ///< Times a thread took it shared, alongside others (for a lock that can be).
    uint64_t waited; ///< Times it was held by another thread, so the taker waited.
    int64_t wait_ticks; ///< Performance-counter ticks spent waiting, summed over the threads.
} WSModLockCost;

#endif
