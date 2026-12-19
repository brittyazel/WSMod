// test_array.c - host unit tests of utils' array
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/array.h"

#include <stdint.h>
#include <stdlib.h>

/// The capacity starts at the minimum and doubles, the elements are kept, and an overflowing count or a zero element
/// size is refused with the array left as it was.
static void test_reserve() {
    int* numbers = nullptr;
    size_t capacity = 0;
    CHECK(wsmod_array_reserve((void**)&numbers, &capacity, 1, sizeof *numbers, 8) && capacity == 8);
    for (int i = 0; i < 8; i++) {
        numbers[i] = i;
    }
    CHECK(wsmod_array_reserve((void**)&numbers, &capacity, 8, sizeof *numbers, 8) && capacity == 8); // room already
    CHECK(wsmod_array_reserve((void**)&numbers, &capacity, 9, sizeof *numbers, 8) && capacity == 16); // doubled
    CHECK(wsmod_array_reserve((void**)&numbers, &capacity, 100, sizeof *numbers, 8) && capacity == 128);
    bool kept = true;
    for (int i = 0; i < 8; i++) {
        kept = kept && numbers[i] == i;
    }
    CHECK(kept);
    // a size that would overflow is refused, and the array stays as it was
    int* before = numbers;
    CHECK(!wsmod_array_reserve((void**)&numbers, &capacity, SIZE_MAX / 2, sizeof *numbers, 8) &&
        numbers == before && capacity == 128);
    free(numbers);

    void* none = nullptr;
    size_t empty = 0;
    CHECK(!wsmod_array_reserve(&none, &empty, 1, 0, 8) && !none && empty == 0); // no size: refused
    CHECK(wsmod_array_reserve(&none, &empty, 3, 1, 0) && empty == 4); // no minimum: from 1, doubled
    free(none);
}

/// Runs test_reserve.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_reserve();
    return check_report();
}
