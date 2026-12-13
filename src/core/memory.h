/*
 * memory.h - writing to the game's code pages
 *
 * Code pages are read-only and executable; this is the one place that writes to them.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_MEMORY_H
#define WSMOD_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Copies `length` bytes into code at `destination`: makes the pages writable,
 * copies, restores the old protection and flushes the instruction cache. */
bool wsmod_memory_write_code(void *destination, const uint8_t *source, size_t length);

#endif
