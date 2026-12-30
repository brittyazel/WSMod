// test_effect.c - host unit tests of `parallel_draws`' `effect`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/effect.h"

#include <stdint.h>
#include <string.h>

static constexpr uint64_t ROOM = 100 * 0x1c;

/// The stand-in for the game's image: a vtable's first four bytes are its RVA.
///
/// @param vtable  A vtable.
/// @return The number there; 0 for none.
static uint32_t rva_of(const void* vtable) {
    uint32_t rva = 0;
    if (vtable) {
        memcpy(&rva, vtable, sizeof rva);
    }
    return rva;
}

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put_pointer(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Stores a 32-bit number.
///
/// @param at      Where.
/// @param number  The number.
static void put_number(uint8_t* at, const uint32_t number) {
    memcpy(at, &number, sizeof number);
}

/// Stores a float.
///
/// @param at      Where.
/// @param number  The number.
static void put_float(uint8_t* at, const float number) {
    memcpy(at, &number, sizeof number);
}

/// Stores how many particles an emitter has.
///
/// @param emitter  The emitter.
/// @param count    How many.
static void put_particles(uint8_t* emitter, const uint64_t count) {
    memcpy(emitter + 0x468, &count, sizeof count);
}

/// The kinds by their vtables; what draws nothing (no particles, hidden, clear) can always be recorded; what draws can
/// be unless its space follows the ground or its points do not fit; and what does not lead to an emitter is the
/// game's to draw.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    alignas(16) uint8_t item[0x58] = {};
    alignas(16) uint8_t shown[0x40] = {};
    alignas(16) uint8_t emitter[0x590] = {};
    alignas(16) uint8_t record[0x40] = {};
    alignas(16) uint8_t vtable[8] = {};
    CHECK(wsmod_effect_kind(nullptr, rva_of) == WSMOD_EFFECT_UNKNOWN);
    CHECK(wsmod_effect_kind(item, rva_of) == WSMOD_EFFECT_UNKNOWN);
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_UNKNOWN, ROOM));
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));

    put_pointer(item + 0x38, shown);
    put_pointer(item + 0x40, emitter);
    put_pointer(emitter, vtable);
    put_pointer(emitter + 0x08, record);
    CHECK(wsmod_effect_emitter(item) == emitter);
    put_number(vtable, 0xb64260);
    CHECK(wsmod_effect_kind(item, rva_of) == WSMOD_EFFECT_PARTICLES);
    put_number(vtable, 0xb643c0);
    CHECK(wsmod_effect_kind(item, rva_of) == WSMOD_EFFECT_RIBBON);
    put_number(vtable, 0xb64310);
    CHECK(wsmod_effect_kind(item, rva_of) == WSMOD_EFFECT_DRAWLESS);
    put_number(vtable, 0xb64268);
    CHECK(wsmod_effect_kind(item, rva_of) == WSMOD_EFFECT_UNKNOWN);

    const uint16_t yes = 1;
    memcpy(shown + 0x34, &yes, sizeof yes);
    put_float(shown + 0x20, 1.0f);
    CHECK(wsmod_effect_draws_nothing(item, WSMOD_EFFECT_PARTICLES));
    CHECK(!wsmod_effect_draws_nothing(item, WSMOD_EFFECT_RIBBON)); // it has no particles to count
    CHECK(wsmod_effect_draws_nothing(item, WSMOD_EFFECT_DRAWLESS));
    put_particles(emitter, 100);
    CHECK(!wsmod_effect_draws_nothing(item, WSMOD_EFFECT_PARTICLES));
    CHECK(wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));
    put_particles(emitter, 101);
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));
    put_particles(emitter, 1);

    // a ribbon's rows (two more than its pieces) of 0x24-byte points: at least three across
    static constexpr uint64_t RIBBON_ROOM = 10 * 5 * 0x24;
    put_number(emitter + 0x55c, 5);
    put_number(emitter + 0x530, 8);
    CHECK(wsmod_effect_recordable(item, WSMOD_EFFECT_RIBBON, RIBBON_ROOM));
    put_number(emitter + 0x530, 9);
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_RIBBON, RIBBON_ROOM));
    put_number(emitter + 0x55c, 0);
    put_number(emitter + 0x530, 14);
    CHECK(wsmod_effect_recordable(item, WSMOD_EFFECT_RIBBON, RIBBON_ROOM));
    put_number(emitter + 0x530, 15);
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_RIBBON, RIBBON_ROOM));
    put_number(emitter + 0x530, 0);

    put_number(record + 0x28, 1);
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));
    CHECK(!wsmod_effect_recordable(item, WSMOD_EFFECT_RIBBON, ROOM));
    put_number(record + 0x08, 2);
    CHECK(wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));
    put_number(record + 0x08, 0);

    put_float(shown + 0x20, 0.0f);
    CHECK(wsmod_effect_draws_nothing(item, WSMOD_EFFECT_PARTICLES));
    CHECK(wsmod_effect_recordable(item, WSMOD_EFFECT_PARTICLES, ROOM));
    put_float(shown + 0x24, 0.5f);
    CHECK(!wsmod_effect_draws_nothing(item, WSMOD_EFFECT_PARTICLES));
    memset(shown + 0x34, 0, sizeof yes);
    CHECK(wsmod_effect_draws_nothing(item, WSMOD_EFFECT_RIBBON));
    return check_report();
}
