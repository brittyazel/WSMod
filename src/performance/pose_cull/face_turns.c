// face_turns.c - the entries of the characters' turns (see face_turns.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "face_turns.h"

#include <stddef.h>

/// The entry by the address's mixed bits, its mark by others of them.
bool wsmod_face_turns_due(WSModFaceTurns* turns, const void* character, const uint32_t now_ms,
                          const uint32_t period_ms) {
    const uint64_t address = (uint64_t)(uintptr_t)character >> 4; // 16-byte aligned: the low bits say nothing
    const uint64_t mixed = address * 0x9e3779b97f4a7c15u;
    const size_t at = (size_t)(mixed >> 52); // 12 bits: WSMOD_FACE_TURNS_ENTRIES
    const uint32_t mark = (uint32_t)(mixed >> 20) | 1; // never 0, which an unused entry has
    atomic_ullong* entry = &turns->entries[at];
    const uint64_t noted = atomic_load_explicit(entry, memory_order_relaxed);
    const bool known = (uint32_t)(noted >> 32) == mark;
    const uint32_t since = now_ms - (uint32_t)noted;
    if (known && since < period_ms) {
        return false;
    }
    const uint32_t early = known ? 0 : mark / 2 % period_ms;
    const uint32_t noted_ms = now_ms - early;
    atomic_store_explicit(entry, (uint64_t)mark << 32 | noted_ms, memory_order_relaxed);
    return true;
}
