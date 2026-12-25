// memory.h - writing to the game's code pages, and reading memory that may not be there
//
// Code pages are read-only and executable; this is the one place that writes to them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_MEMORY_H
#define WSMOD_MEMORY_H

#include <stddef.h>
#include <stdint.h>

/// Call to patch game code. Pass the destination and the new bytes; page protection and the instruction cache
/// are handled for you.
///
/// @param destination  Where in memory to write.
/// @param source       The bytes to copy.
/// @param length       How many bytes to copy.
/// @return False if the write fails.
[[nodiscard]] bool wsmod_memory_write_code(void* destination, const uint8_t* source, size_t length);

/// Call to copy bytes out of the process without faulting, when the address may be bad (a pointer taken from game
/// data, say). Addresses below 0x10000 are refused without trying.
///
/// @param address  Where to read from.
/// @param out      Receives the bytes.
/// @param size     How many bytes to copy.
/// @return True if all `size` bytes were copied.
[[nodiscard]] bool wsmod_memory_read(uint64_t address, void* out, size_t size);

/// Call to follow a pointer the game keeps without faulting, one step after the other: any address does.
///
/// @param address  Where the pointer is: the object and its offset in it.
/// @return It; 0 if it cannot be read.
[[nodiscard]] static inline uint64_t wsmod_memory_pointer(const uint64_t address) {
    uint64_t pointer;
    return wsmod_memory_read(address, &pointer, sizeof pointer) ? pointer : 0;
}

/// Call to check, before reading memory in place, that `size` bytes from `start` are there to read: committed,
/// readable and not a guard page (bytes the game left next to data it gave us, say). Another thread may still free
/// them later; use it for memory that stays.
///
/// @param start  The first byte.
/// @param size   How many bytes.
/// @return True if every page they are on can be read.
[[nodiscard]] bool wsmod_memory_readable(const void* start, size_t size);

#endif
