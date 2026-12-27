// test_offscreen.c - host unit tests of `parallel_draws`' `offscreen`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/offscreen.h"

#include <stdint.h>
#include <string.h>

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Only a batch whose owner has the bit and whose first item's entry is of kind 1; with a pointer missing on the way to
/// the kind it says yes, so that the game draws it.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    alignas(16) uint8_t handler[0x18] = {};
    alignas(16) uint8_t owner[0x578] = {};
    alignas(16) uint8_t item[0x48] = {};
    alignas(16) uint8_t model[0x458] = {};
    alignas(16) uint8_t submesh[0x18] = {};
    alignas(16) uint8_t entries[3 * 0x60] = {};
    alignas(16) uint8_t helper[0x458] = {};
    const int32_t kinds[] = {0, 2, 1, 3};
    put_pointer(item + 0x30, model);
    put_pointer(item + 0x40, submesh);
    put_pointer(model + 0x450, entries);
    put_pointer(helper + 0x450, kinds);
    const uint16_t entry = 2;
    memcpy(submesh + 0x16, &entry, sizeof entry);
    entries[1 * 0x60 + 0x58] = 1; // another entry's, of kind 2
    entries[2 * 0x60 + 0x58] = 2; // this one's: kinds[2] is 1

    CHECK(!wsmod_offscreen_batch(handler, item, helper)); // no owner
    put_pointer(handler + 0x10, owner);
    owner[0x570] = 0xfe;
    CHECK(!wsmod_offscreen_batch(handler, item, helper)); // every bit but that one
    owner[0x570] = 0x01;
    CHECK(wsmod_offscreen_batch(handler, item, helper));
    for (uint8_t kind = 0; kind < 4; kind++) {
        entries[2 * 0x60 + 0x58] = kind;
        CHECK(wsmod_offscreen_batch(handler, item, helper) == (kind == 2));
    }

    CHECK(wsmod_offscreen_batch(handler, item, nullptr));
    CHECK(wsmod_offscreen_batch(handler, nullptr, helper));
    put_pointer(model + 0x450, nullptr);
    CHECK(wsmod_offscreen_batch(handler, item, helper));
    put_pointer(model + 0x450, entries);
    put_pointer(item + 0x40, nullptr);
    CHECK(wsmod_offscreen_batch(handler, item, helper));
    put_pointer(item + 0x40, submesh);
    put_pointer(item + 0x30, nullptr);
    CHECK(wsmod_offscreen_batch(handler, item, helper));
    put_pointer(item + 0x30, model);
    put_pointer(helper + 0x450, nullptr);
    CHECK(wsmod_offscreen_batch(handler, item, helper));
    return check_report();
}
