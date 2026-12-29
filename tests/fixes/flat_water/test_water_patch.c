// test_water_patch.c - host unit tests of `flat_water`'s `water_patch`, on a program made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "fixes/flat_water/water_patch.h"
#include "utils/dxbc.h"
#include "utils/shader_code.h"

#include <stdlib.h>
#include <string.h>

/// yzwy and xyzx, as an operand has them.
static constexpr uint32_t WAVES = 0x100796;
static constexpr uint32_t OTHERS = 0x100246;

/// The program: something before, the square of the length of register 1 into component y of register 6, one over its
/// root, and what comes after.
static const uint32_t CODE[] = {
        0x40, 0, // pixel shader 4.0; the length
        0x05000036, 0x001000f2, 2, 0x00100e46, 3, // mov r2, r3
        0x07000010, 0x00100022, 6, WAVES, 1, WAVES, 1, // dp3 r6.y, r1.yzwy, r1.yzwy
        0x05000044, 0x00100022, 6, 0x0010001a, 6, // rsq r6.y, r6.y
        0x0100003e, // ret
    };
static constexpr size_t SQUARE = 7; ///< Where the square is.
static constexpr size_t ROOT = 14;

enum { TOKENS = sizeof CODE / sizeof CODE[0], HEAD = 32 + 2 * 4, SIZE = HEAD + 8 + TOKENS * 4 + 8 + 12 };

static uint8_t g_shader[SIZE];
static uint8_t g_out[SIZE + WSMOD_WATER_PATCH_BYTES];

/// Writes a number of 32 bits.
static void put(uint8_t* at, const uint32_t number) {
    memcpy(at, &number, sizeof number);
}

/// Makes a shader of the program, with a chunk behind it.
///
/// @param code  The program.
static void make(const uint32_t code[TOKENS]) {
    memset(g_shader, 0, sizeof g_shader);
    memcpy(g_shader, "DXBC", 4);
    put(g_shader + 20, 1);
    put(g_shader + 24, SIZE);
    put(g_shader + 28, 2);
    put(g_shader + 32, HEAD);
    put(g_shader + 36, HEAD + 8 + TOKENS * 4);
    memcpy(g_shader + HEAD, "SHDR", 4);
    put(g_shader + HEAD + 4, TOKENS * 4);
    memcpy(g_shader + HEAD + 8, code, TOKENS * 4);
    put(g_shader + HEAD + 12, TOKENS);
    uint8_t* last = g_shader + HEAD + 8 + TOKENS * 4;
    memcpy(last, "STAT", 4);
    put(last + 4, 12);
    memcpy(last + 8, "twelve bytes", 12);
    wsmod_dxbc_seal(g_shader, SIZE);
}

/// Patches it.
///
/// @return The size of what came out.
static size_t patch() {
    memset(g_out, 0, sizeof g_out);
    return wsmod_water_patch(g_shader, SIZE, g_out, sizeof g_out);
}

/// One instruction comes in between the two, on the same component; all else stays, moved as far as it has to be.
static void test_patched() {
    make(CODE);
    CHECK(patch() == SIZE + 28);
    CHECK(wsmod_dxbc_valid(g_out, SIZE + 28));
    uint8_t sum[WSMOD_DXBC_CHECKSUM_SIZE];
    wsmod_dxbc_checksum(g_out, SIZE + 28, sum);
    CHECK(memcmp(sum, g_out + 4, sizeof sum) == 0);
    WSModDxbcChunk code;
    CHECK(wsmod_dxbc_find(g_out, SIZE + 28, "SHDR", &code) && code.size == (TOKENS + 7) * 4);
    uint32_t tokens[TOKENS + 7];
    memcpy(tokens, code.data, sizeof tokens);
    CHECK(tokens[1] == TOKENS + 7);
    CHECK(memcmp(&tokens[2], &CODE[2], (ROOT - 2) * 4) == 0);
    const uint32_t largest[6] = {0x07000034, 0x00100022, 6, 0x0010001a, 6, 0x00004001}; // max r6.y, r6.y, a number
    CHECK(memcmp(&tokens[ROOT], largest, sizeof largest) == 0);
    float least;
    memcpy(&least, &tokens[ROOT + 6], sizeof least);
    CHECK(least > 0.0f && least < 1e-9f);
    CHECK(memcmp(&tokens[ROOT + 7], &CODE[ROOT], (TOKENS - ROOT) * 4) == 0);
    WSModDxbcChunk last;
    CHECK(wsmod_dxbc_find(g_out, SIZE + 28, "STAT", &last) && memcmp(last.data, "twelve bytes", 12) == 0);
}

/// Makes a program with one token changed and tries to patch it.
///
/// @param at     Which.
/// @param token  What it is to be.
/// @return The size of what came out.
static size_t patch_with(const size_t at, const uint32_t token) {
    uint32_t code[TOKENS];
    memcpy(code, CODE, sizeof code);
    code[at] = token;
    make(code);
    return patch();
}

/// Anything else is left alone: two readings of a register, two registers, another result, no root after it.
static void test_others() {
    CHECK(patch_with(SQUARE + 3, OTHERS) == 0);
    CHECK(patch_with(SQUARE + 5, OTHERS) == 0);
    CHECK(patch_with(SQUARE + 6, 2) == 0);
    CHECK(patch_with(ROOT + 4, 5) == 0);
    CHECK(patch_with(ROOT + 1, 0x00100012) == 0);
    CHECK(patch_with(ROOT, 0x0500004b) == 0);
    CHECK(patch_with(ROOT, 0x00000044) == 0); // an instruction of no length
}

/// What is no shader, or cut short, or has no room, gives nothing, and nothing past the end is read.
static void test_broken() {
    make(CODE);
    CHECK(wsmod_water_patch(g_shader, SIZE, g_out, SIZE + 27) == 0);
    for (size_t size = 0; size < SIZE; size += 3) {
        uint8_t* cut = malloc(size + 1); // so that reading past the end is seen
        CHECK(cut != nullptr);
        if (!cut) {
            return;
        }
        memcpy(cut, g_shader, size);
        CHECK(wsmod_water_patch(cut, size, g_out, sizeof g_out) == 0);
        free(cut);
    }
    CHECK(wsmod_water_patch(nullptr, 0, g_out, sizeof g_out) == 0);
}

/// Only the game's own are to be patched: by the checksum, here that of LandWaterPS' second version.
static void test_needed() {
    make(CODE);
    CHECK(!wsmod_water_patch_needed(g_shader, SIZE) && !wsmod_water_patch_needed(nullptr, 0));
    const uint8_t known[WSMOD_DXBC_CHECKSUM_SIZE] = {
            0x06, 0x69, 0x27, 0x7d, 0xde, 0xa1, 0x6f, 0xf5, 0x9f, 0xf1, 0x64, 0x65, 0xb8, 0x7c, 0xb7, 0x23,
        };
    memcpy(g_shader + 4, known, sizeof known);
    CHECK(wsmod_water_patch_needed(g_shader, SIZE));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_patched();
    test_others();
    test_broken();
    test_needed();
    return check_report();
}
