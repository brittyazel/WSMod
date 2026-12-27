// left_loads.c - a set of resources that several threads add to at once (see left_loads.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "left_loads.h"

#include <stdatomic.h>
#include <stdint.h>

/// The slot a resource is looked for in first. The game's objects are 16 bytes apart at least, and many are the same
/// size, so the address is multiplied to spread them.
///
/// @param resource  The resource.
/// @return A slot.
static size_t first_slot(const void* resource) {
    const uint64_t spread = ((uint64_t)(uintptr_t)resource >> 4) * 0x9e3779b97f4a7c15u; // 2^64 / the golden ratio
    return (size_t)(spread >> 32) % WSMOD_LEFT_LOADS_SLOTS;
}

/// Looks from the resource's first slot on until it finds the resource or takes a free slot for it, with a
/// compare-and-exchange: of two threads that add the same one, the second finds the first's.
WSModLeftLoadAdded wsmod_left_loads_add(WSModLeftLoads* loads, void* resource, const size_t kind) {
    size_t slot = first_slot(resource);
    for (size_t looked = 0; looked < WSMOD_LEFT_LOADS_SLOTS; looked++) {
        WSModLeftLoad* at = &loads->slots[slot];
        void* there = atomic_load_explicit(&at->resource, memory_order_relaxed);
        if (!there) {
            if (atomic_load_explicit(&loads->count, memory_order_relaxed) >= WSMOD_LEFT_LOADS_MOST) {
                return WSMOD_LEFT_LOAD_NO_ROOM;
            }
            if (atomic_compare_exchange_strong_explicit(&at->resource, &there, resource, memory_order_relaxed,
                                                        memory_order_relaxed)) {
                at->kind = kind;
                atomic_fetch_add_explicit(&loads->count, 1, memory_order_relaxed);
                return WSMOD_LEFT_LOAD_ADDED;
            }
            // another thread took the slot: `there` is its resource now
        }
        if (there == resource) {
            return WSMOD_LEFT_LOAD_REPEATED;
        }
        slot = (slot + 1) % WSMOD_LEFT_LOADS_SLOTS;
    }
    return WSMOD_LEFT_LOAD_NO_ROOM;
}

/// Goes through the slots only when the set holds something (nearly always it does not).
void wsmod_left_loads_take(WSModLeftLoads* loads, WSModLeftLoadDo* act) {
    if (atomic_load_explicit(&loads->count, memory_order_relaxed) == 0) {
        return;
    }
    for (size_t slot = 0; slot < WSMOD_LEFT_LOADS_SLOTS; slot++) {
        WSModLeftLoad* at = &loads->slots[slot];
        void* resource = atomic_load_explicit(&at->resource, memory_order_relaxed);
        if (resource) {
            act(resource, at->kind);
            atomic_store_explicit(&at->resource, nullptr, memory_order_relaxed);
        }
    }
    atomic_store_explicit(&loads->count, 0, memory_order_relaxed);
}
