// test_face_turns.c - host unit tests of `pose_cull`'s `face_turns`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/pose_cull/face_turns.h"

#include <stddef.h>

static constexpr uint32_t PERIOD = 500;
static constexpr size_t CROWD = 300;

/// A character's address: 16-byte aligned like the game's, scattered, so that some share an entry. It is never read.
///
/// @param i  Which character.
/// @return The address.
static const void* character(const size_t i) {
    uint64_t mixed = (i + 1) * 0x9e3779b97f4a7c15u; // splitmix64
    mixed = (mixed ^ (mixed >> 30)) * 0xbf58476d1ce4e5b9u;
    mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebu;
    mixed ^= mixed >> 31;
    const uintptr_t address = 0x180000000u + (uintptr_t)(mixed >> 36) * 16; // 28 bits
    return (const void*)address;
}

/// One character over 10 s of 10 ms frames, across the clock's wrap: due at once, again within a period, and from then
/// on once a period.
static void test_one() {
    static WSModFaceTurns turns;
    const uint32_t start = UINT32_MAX - 4000;
    CHECK(wsmod_face_turns_due(&turns, character(1), start, PERIOD));
    uint32_t last = 0;
    uint32_t count = 0;
    uint32_t longest = 0;
    for (uint32_t at = 10; at <= 10000; at += 10) {
        if (wsmod_face_turns_due(&turns, character(1), start + at, PERIOD)) {
            longest = at - last > longest ? at - last : longest;
            last = at;
            count++;
        }
    }
    CHECK(longest <= PERIOD && count >= 19 && count <= 21);
}

/// A crowd: nobody waits longer than a period, though some share an entry; each frame after the first few periods only
/// a small share is due, and no frame has more than a few times its part.
static void test_crowd() {
    static WSModFaceTurns turns;
    static uint32_t last[CROWD];
    uint32_t longest = 0;
    uint32_t most = 0;
    uint32_t total = 0;
    for (uint32_t at = 0; at < 5000; at += 10) {
        uint32_t due = 0;
        for (size_t i = 0; i < CROWD; i++) {
            if (wsmod_face_turns_due(&turns, character(i), at, PERIOD)) {
                longest = at - last[i] > longest ? at - last[i] : longest;
                last[i] = at;
                due++;
            }
        }
        if (at == 0) {
            CHECK(due == CROWD);
        }
        else {
            most = due > most ? due : most;
            total += due;
        }
    }
    size_t used = 0;
    for (size_t i = 0; i < WSMOD_FACE_TURNS_ENTRIES; i++) {
        used += atomic_load(&turns.entries[i]) != 0 ? 1 : 0;
    }
    CHECK(used < CROWD); // some did share an entry
    CHECK(longest <= PERIOD);
    CHECK(total < CROWD * 499 / 10); // of all asked, under a tenth
    CHECK(most < CROWD / 5);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_one();
    test_crowd();
    return check_report();
}
