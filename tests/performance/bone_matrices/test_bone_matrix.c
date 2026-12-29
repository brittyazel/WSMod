// test_bone_matrix.c - host unit tests of `bone_matrices`' `bone_matrix`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/bone_matrices/bone_matrix.h"

#include <math.h>
#include <string.h>

static constexpr size_t BONE_BYTES = 0x160;

/// A bone: only bytes, where the game's function has them.
typedef struct {
    alignas(16) uint8_t bytes[BONE_BYTES];
} Bone;

/// Fills a bone with bytes that are none of its own, then its turn, size, and place.
///
/// @param turn   The turn.
/// @param size   The size.
/// @param place  The place.
/// @return The bone, its matrix worked out.
static Bone made(const float turn[4], const float size[3], const float place[3]) {
    Bone bone;
    memset(bone.bytes, 0xcd, sizeof bone.bytes);
    memcpy(bone.bytes + 0xa0, turn, 4 * sizeof turn[0]);
    memcpy(bone.bytes + 0x20, size, 3 * sizeof size[0]);
    memcpy(bone.bytes + 0xe0, place, 3 * sizeof place[0]);
    wsmod_bone_matrix_make(bone.bytes);
    return bone;
}

/// Whether a bone's matrix is this one, to the last bit.
///
/// @param bone      The bone.
/// @param expected  The matrix.
/// @return True if it is.
static bool is(const Bone* bone, const float expected[16]) {
    return memcmp(bone->bytes + 0x120, expected, 16 * sizeof expected[0]) == 0;
}

/// A quarter turn about y: x goes to -z and z to x, each by its own size; the place is the last row.
static void test_turn() {
    const float half = sqrtf(0.5f);
    const float turn[4] = {0.0f, half, 0.0f, half};
    const float size[3] = {2.0f, 3.0f, 4.0f};
    const float place[3] = {10.0f, 20.0f, 30.0f};
    const Bone bone = made(turn, size, place);
    const float expected[16] = {0, 0, -2, 0, 0, 3, 0, 0, 4, 0, 0, 0, 10, 20, 30, 1};
    float matrix[16];
    memcpy(matrix, bone.bytes + 0x120, sizeof matrix);
    for (size_t i = 0; i < 16; i++) {
        CHECK(near(matrix[i], expected[i], 1e-5f));
    }
}

/// Values the game's own code gave (build 16042, run outside the game), to the last bit: one turn about all three axes,
/// one that is not of length 1, which the game does not mind either.
static void test_same_as_the_game() {
    const float turned_turn[4] = {0.1f, -0.35f, 0.62f, 0.69f};
    const float turned_size[3] = {1.1f, 0.9f, 1.25f};
    const float turned_place[3] = {-4095.07f, 12.3f, 0.0471f};
    const float turned_expected[16] = {
            -0x1.f16b4ep-7f, 0x1.ba732ep-1f, 0x1.55dcc6p-1f, 0x0p+0f, -0x1.aa8438p-1f, 0x1.8548a8p-3f,
            -0x1.10cb2ap-2f, 0x0p+0f, -0x1.cb851cp-2f, -0x1.6e147ap-1f, 0x1.d66668p-1f, 0x0p+0f,
            -0x1.ffe23ep+11f, 0x1.89999ap+3f, 0x1.81d7dcp-5f, 0x1p+0f,
        };
    const Bone turned_bone = made(turned_turn, turned_size, turned_place);
    CHECK(is(&turned_bone, turned_expected));
    const float long_turn[4] = {0.8f, 1.3f, -0.45f, 0.27f};
    const float long_size[3] = {0.33f, -2.0f, 1.0f};
    const float long_place[3] = {1e-6f, 3e5f, -7.7f};
    const float long_expected[16] = {
            -0x1.d68db6p-1f, 0x1.366128p-1f, -0x1.e085b2p-2f, 0x0p+0f, -0x1.29581p+2f, 0x1.5eb854p+0f,
            0x1.79db2p+0f, -0x0p+0f, -0x1.26e94p-6f, -0x1.9a1cacp+0f, -0x1.d47aep+1f, 0x0p+0f, 0x1.0c6f7ap-20f,
            0x1.24f8p+18f, -0x1.ecccccp+2f, 0x1p+0f,
        };
    const Bone long_bone = made(long_turn, long_size, long_place);
    CHECK(is(&long_bone, long_expected));
    // one for which each number on the diagonal comes out otherwise when its two sums change places
    const float order_turn[4] = {-0.660f, 0.419f, 0.085f, 0.148f};
    const float ones[3] = {1.0f, 1.0f, 1.0f};
    const float order_expected[16] = {
            0x1.44d3bep-1f, -0x1.0e4b88p-1f, -0x1.e3c96ap-3f, 0x0p+0f, -0x1.280f14p-1f, 0x1.d46094p-4f,
            -0x1.fc6fbep-4f, 0x0p+0f, 0x1.8372ep-7f, 0x1.10fcf8p-2f, -0x1.c750ccp-3f, 0x0p+0f, 0x1p+0f, 0x1p+0f,
            0x1p+0f, 0x1p+0f,
        };
    const Bone order_bone = made(order_turn, ones, ones);
    CHECK(is(&order_bone, order_expected));
}

/// Nothing but the matrix and the mark that it is made is written.
static void test_writes() {
    const float turn[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float ones[3] = {1.0f, 1.0f, 1.0f};
    const Bone bone = made(turn, ones, ones);
    const float expected[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 1, 1};
    CHECK(is(&bone, expected));
    uint32_t mark;
    memcpy(&mark, bone.bytes + 0x18, sizeof mark);
    CHECK(mark == 1);
    for (size_t i = 0; i < BONE_BYTES; i++) {
        const bool given = (i >= 0x20 && i < 0x2c) || (i >= 0xa0 && i < 0xb0) || (i >= 0xe0 && i < 0xec);
        const bool written = (i >= 0x18 && i < 0x1c) || i >= 0x120;
        CHECK(given || written || bone.bytes[i] == 0xcd);
    }
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_turn();
    test_same_as_the_game();
    test_writes();
    return check_report();
}
