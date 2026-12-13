// memory.h - writing to the game's code pages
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

#endif
