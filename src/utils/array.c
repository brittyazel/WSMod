// array.c - room in a growing array (see array.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "array.h"

#include <stdint.h>
#include <stdlib.h>

/// Doubles until there is room, refusing sizes that would overflow.
bool wsmod_array_reserve(void** array, size_t* capacity, const size_t needed, const size_t element_size,
                         const size_t minimum) {
    if (needed <= *capacity) {
        return true;
    }
    if (element_size == 0) {
        return false;
    }
    size_t wanted = *capacity >= minimum ? *capacity : minimum;
    if (wanted == 0) {
        wanted = 1;
    }
    while (wanted < needed) {
        if (wanted > SIZE_MAX / 2) {
            return false;
        }
        wanted *= 2;
    }
    if (wanted > SIZE_MAX / element_size) {
        return false;
    }
    void* grown = realloc(*array, wanted * element_size);
    if (!grown) {
        return false;
    }
    *array = grown;
    *capacity = wanted;
    return true;
}
