// stand_in_memory.c - wsmod_memory_read for the tests of modules that read the game's memory
//
// Linked, it takes the place of platform/memory. What the test made can be read; a null pointer, and what is a little
// past one, cannot.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "platform/memory.h"

#include <string.h>

/// Copies it, if the address can be one.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    if (address < 0x10000) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}
