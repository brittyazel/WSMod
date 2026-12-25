// test_building.c - host unit tests of `parallel_draws`' `building`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/building.h"

#include <stdint.h>
#include <string.h>

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Loading while its file has a load, also one that is done but not yet finished; not once that is gone. With a pointer
/// missing on the way it says loading: such an item is the game's to draw.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    alignas(16) uint8_t item[0x40] = {};
    alignas(16) uint8_t part[0x1a0] = {};
    alignas(16) uint8_t file[0xa0] = {};
    alignas(16) uint8_t load[8] = {};
    CHECK(wsmod_building_loading(nullptr));
    CHECK(wsmod_building_loading(item));
    put_pointer(item + 0x30, part);
    CHECK(wsmod_building_loading(item));
    put_pointer(part + 0x18, file);
    CHECK(!wsmod_building_loading(item));
    put_pointer(file, load);
    CHECK(wsmod_building_loading(item));
    put_pointer(file, nullptr);
    CHECK(!wsmod_building_loading(item));
    return check_report();
}
