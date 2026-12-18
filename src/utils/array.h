// array.h - room in a growing array
//
// For arrays filled as things are noted (draw calls, say), kept between uses so they stop reallocating once large
// enough. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ARRAY_H
#define WSMOD_ARRAY_H

#include <stddef.h>

/// Call to make room for at least `needed` elements in the array `*array`, which has room for `*capacity` (nullptr
/// and 0 at first): grows it to `minimum` elements or twice its size, more if that is not enough. What it holds is
/// kept. Free it with free().
///
/// @param array         The array (realloc'ed).
/// @param capacity      How many elements it has room for; updated.
/// @param needed        How many it must have room for.
/// @param element_size  The size of one element, in bytes; not 0.
/// @param minimum       The fewest elements to make room for, when it grows.
/// @return False if there is no memory, or the size would overflow: the array and `*capacity` are as they were.
[[nodiscard]] bool wsmod_array_reserve(void** array, size_t* capacity, size_t needed, size_t element_size,
                                       size_t minimum);

#endif
