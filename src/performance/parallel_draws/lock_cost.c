// lock_cost.c - see lock_cost.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lock_cost.h"

/// Adds one to `taken` or `shared`.
void wsmod_lock_counts_took(WSModLockCounts* counts, const bool exclusive) {
    atomic_fetch_add_explicit(exclusive ? &counts->taken : &counts->shared, 1, memory_order_relaxed);
}

/// Adds one wait and its time.
void wsmod_lock_counts_waited(WSModLockCounts* counts, const int64_t ticks) {
    atomic_fetch_add_explicit(&counts->waited, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&counts->wait_ticks, ticks, memory_order_relaxed);
}

/// Swaps each count for 0.
WSModLockCost wsmod_lock_counts_take(WSModLockCounts* counts) {
    const WSModLockCost cost = {
            .taken = atomic_exchange_explicit(&counts->taken, 0, memory_order_relaxed),
            .shared = atomic_exchange_explicit(&counts->shared, 0, memory_order_relaxed),
            .waited = atomic_exchange_explicit(&counts->waited, 0, memory_order_relaxed),
            .wait_ticks = atomic_exchange_explicit(&counts->wait_ticks, 0, memory_order_relaxed),
        };
    return cost;
}

/// Field by field.
void wsmod_lock_cost_add(WSModLockCost* sum, const WSModLockCost* more) {
    sum->taken += more->taken;
    sum->shared += more->shared;
    sum->waited += more->waited;
    sum->wait_ticks += more->wait_ticks;
}
