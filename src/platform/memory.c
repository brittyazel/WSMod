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

/// Uses ReadProcessMemory on our own process, which reports a bad address as a failure instead of crashing.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    SIZE_T got = 0;
    return address >= 0x10000 &&
        ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)address, out, size, &got) && got == size;
}

/// Makes the pages writable, copies the bytes, restores the old protection and flushes the instruction cache.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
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
