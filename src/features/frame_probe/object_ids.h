// object_ids - short numbers for the game's D3D11 objects
//
// A frame log that printed raw pointers would be unreadable, and the same pointer can be reused for a new object
// once the old one is released. Each object the probe sees created gets a small number, the order it was made in,
// and the log speaks of "texture 7" or "ps 45". This is the table from pointer to number: a fixed-size open
// addressing hash table. Creating a new object at an address that is already in the table replaces the old entry.
//
// Not thread-safe: the caller holds a lock. No Windows headers: host-tested.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FRAME_PROBE_OBJECT_IDS_H
#define WSMOD_FRAME_PROBE_OBJECT_IDS_H

#include <stdint.h>

/// How many objects one table can hold. Kept well above what the game makes of one kind, so the table stays sparse.
constexpr uint32_t WSMOD_OBJECT_IDS_CAPACITY = 16384;

/// One table. Zero it before use (a static one already is).
typedef struct {
    const void* keys[WSMOD_OBJECT_IDS_CAPACITY];
    uint32_t ids[WSMOD_OBJECT_IDS_CAPACITY];
    uint32_t count; // entries in use
    uint32_t next_id; // the number the next new object gets, minus one
} WSModObjectIds;

/// Call when an object is created: gives it the next number, replacing whatever was stored for that address.
///
/// @param table   The table.
/// @param object  The object's address. nullptr is ignored.
/// @return The new number (1 or more), or 0 if the table is full or the object is nullptr.
uint32_t wsmod_object_ids_add(WSModObjectIds* table, const void* object);

/// Call to look an object up.
///
/// @param table   The table.
/// @param object  The object's address. May be nullptr.
/// @return Its number, or 0 if it was never added (or is nullptr).
[[nodiscard]] uint32_t wsmod_object_ids_find(const WSModObjectIds* table, const void* object);

#endif
