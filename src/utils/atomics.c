// atomics.c - small operations on C11 atomics (see atomics.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "atomics.h"

/// Compare-exchanges until the maximum is at least `value`; a failed exchange reloads what another thread stored.
void wsmod_atomics_raise_i64(atomic_llong* maximum, const int64_t value) {
    long long seen = atomic_load_explicit(maximum, memory_order_relaxed);
    while (value > seen &&
        !atomic_compare_exchange_weak_explicit(maximum, &seen, value, memory_order_relaxed, memory_order_relaxed)) {}
}

/// Compare-exchanges until the maximum is at least `value`; a failed exchange reloads what another thread stored.
void wsmod_atomics_raise_u32(atomic_uint* maximum, const uint32_t value) {
    unsigned int seen = atomic_load_explicit(maximum, memory_order_relaxed);
    while (value > seen &&
        !atomic_compare_exchange_weak_explicit(maximum, &seen, value, memory_order_relaxed, memory_order_relaxed)) {}
}
