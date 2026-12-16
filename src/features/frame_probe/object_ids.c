// object_ids.c - pointer to number, open addressing with linear probing
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_ids.h"

#include <stddef.h>

/// Where to start looking for an address: its bits mixed, so objects allocated close together spread out.
static uint32_t slot_of(const void* object) {
    uint64_t x = (uint64_t)(uintptr_t)object;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    return (uint32_t)(x % WSMOD_OBJECT_IDS_CAPACITY);
}

/// Finds the address's slot, or the empty slot where it would go.
static uint32_t probe(const WSModObjectIds* table, const void* object) {
    uint32_t slot = slot_of(object);
    while (table->keys[slot] && table->keys[slot] != object) {
        slot = (slot + 1) % WSMOD_OBJECT_IDS_CAPACITY;
    }
    return slot;
}

/// Stores the next number at the address's slot. Refuses a new address once the table is three quarters full, so a
/// probe always reaches an empty slot.
uint32_t wsmod_object_ids_add(WSModObjectIds* table, const void* object) {
    if (!object) {
        return 0;
    }
    const uint32_t slot = probe(table, object);
    if (!table->keys[slot]) {
        if (table->count >= WSMOD_OBJECT_IDS_CAPACITY / 4 * 3) {
            return 0;
        }
        table->keys[slot] = object;
        table->count++;
    }
    table->ids[slot] = ++table->next_id;
    return table->ids[slot];
}

/// Returns the number at the address's slot, 0 if the slot is empty.
uint32_t wsmod_object_ids_find(const WSModObjectIds* table, const void* object) {
    if (!object) {
        return 0;
    }
    const uint32_t slot = probe(table, object);
    return table->keys[slot] ? table->ids[slot] : 0;
}
