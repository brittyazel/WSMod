// memory.c - writing into the game's code
//
// Code pages are read-only, so a write lifts the protection for the copy, restores it, and flushes
// the instruction cache.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "memory.h"

#include <string.h>
#include <windows.h>

/// Writes bytes into code: makes the pages writable, copies, restores the old protection and flushes
/// the instruction cache.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, size_t length) {
    // code pages are read-only: lift the protection for the copy only
    DWORD old_protection;
    if (!VirtualProtect(destination, length, PAGE_EXECUTE_READWRITE, &old_protection)) {
        return false;
    }

    memcpy(destination, source, length);

    // put the original protection back; the CPU may have cached the old instructions, so flush
    DWORD ignored;
    VirtualProtect(destination, length, old_protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), destination, length);
    return true;
}
