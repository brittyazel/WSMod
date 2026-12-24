// test_fog_patch.c - host unit tests of `lighting`'s `fog_patch`
//
// The shaders are made up here: a container with the few instructions the patch looks for, not the game's.
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/fog_patch.h"
#include "utils/dxbc.h"

#include <stdlib.h>
#include <string.h>

/// A container with a chunk of code and one behind it, in words: 8 of header, 2 offsets, the code's chunk (2 and 18),
/// then 3 for the other's.
constexpr size_t WORDS = 33;
constexpr size_t CODE = 12;

/// Fills a made-up shader: 3 temporaries, r1.w = dp3(r2, r2), ret.
///
/// @param words  Receives it.
static void fill(uint32_t words[WORDS]) {
    static const uint32_t shader[WORDS] = {
        0x43425844, 0, 0, 0, 0, 1, WORDS * 4, 2, 40, 120, // the header and where the chunks are
        0x52444853, 18 * 4, // "SHDR"
        0x40, 18, // pixel shader 4.0, its length in words
        0x02000068, 3, // dcl_temps 3
        0x05000036, 0x00100012, 0, 0x0010000a, 1, // mov r0.x, r1.x
        0x07000010, 0x00100082, 1, 0x00100246, 2, 0x00100246, 2, // dp3 r1.w, r2.xyz, r2.xyz
        0x0100003e, 0x0100003e, // ret, twice
        0x54415453, 4, 0x1234, // "STAT"
    };
    memcpy(words, shader, sizeof shader);
    wsmod_dxbc_seal(words, sizeof shader);
}

/// The three instructions go in after the dp3, with a temporary more; the lengths, the other chunk's place and the
/// checksum follow, and all the rest is as it was.
static void test_patch() {
    uint32_t before[WORDS];
    fill(before);
    size_t size = 0;
    uint32_t* after = wsmod_fog_patch(before, sizeof before, &size);
    CHECK(after && size == sizeof before + 100 && wsmod_dxbc_valid(after, size));
    if (!after) {
        return;
    }
    uint8_t checksum[16];
    wsmod_dxbc_checksum(after, size, checksum);
    CHECK(memcmp(&after[1], checksum, sizeof checksum) == 0);
    WSModDxbcChunk code;
    WSModDxbcChunk other;
    CHECK(wsmod_dxbc_find(after, size, "SHDR", &code) && code.size == 18 * 4 + 100);
    CHECK(wsmod_dxbc_find(after, size, "STAT", &other) && other.size == 4 && memcmp(other.data, &before[32], 4) == 0);
    CHECK(after[CODE + 1] == 18 + 25 && after[CODE + 3] == 4);
    static const uint32_t added[25] = {
        0x08000010, 0x00100012, 3, 0x00100246, 2, 0x00208246, 1, 3, // dp3 r3.x, r2.xyz, cb1[3].xyz
        0x0a000032, 0x00100082, 1, 0x8010000a, 0x41, 3, 0x0010000a, 3, 0x0010003a, 1, // mad r1.w, -r3.x, r3.x, r1.w
        0x07000034, 0x00100082, 1, 0x0010003a, 1, 0x00004001, 0, // max r1.w, r1.w, 0
    };
    CHECK(memcmp(&after[CODE + 16], added, sizeof added) == 0);
    CHECK(memcmp(&after[CODE + 4], &before[CODE + 4], 12 * 4) == 0);
    CHECK(memcmp(&after[CODE + 16 + 25], &before[CODE + 16], 2 * 4) == 0);
    free(after);
}

/// Refused: code whose first dp3 is of two different things, or into more than one channel, code without one, an
/// instruction that runs past the end, and what is no shader.
static void test_refused() {
    static const struct {
        size_t at;
        uint32_t value;
    } changes[] = {{CODE + 15, 1}, {CODE + 10, 0x001000c2}, {CODE + 9, 0x07000000}, {CODE + 9, 0x7f000010},
                   {CODE + 4, 0x00000036}, {CODE + 2, 0x02000067}, {0, 0}};
    for (size_t i = 0; i < sizeof changes / sizeof changes[0]; i++) {
        uint32_t words[WORDS];
        fill(words);
        words[changes[i].at] = changes[i].value;
        size_t size = 0;
        void* patched = wsmod_fog_patch(words, sizeof words, &size);
        CHECK(!patched);
        free(patched);
    }
}

/// Only the game's own variants are known.
static void test_variant() {
    uint32_t words[WORDS];
    fill(words);
    CHECK(wsmod_fog_variant(words, sizeof words) == -1);
    CHECK(wsmod_fog_variant(nullptr, 0) == -1 && wsmod_fog_variant(words, 8) == -1);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_patch();
    test_refused();
    test_variant();
    return check_report();
}
