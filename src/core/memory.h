/* memory - writing to the game's (read-only, executable) code pages. */
#ifndef WSMOD_MEMORY_H
#define WSMOD_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Copies `length` bytes into code at `destination`: makes the pages writable,
 * copies, restores the old protection and flushes the instruction cache. */
bool wsmod_memory_write_code(void *destination, const uint8_t *source, size_t length);

#endif
