// test_body_box.c - host unit tests of `utils/body_box`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/body_box.h"

#include <math.h>

/// Whether two numbers are as good as the same.
///
/// @param first   One.
/// @param second  The other.
/// @return True if they are.
static bool same(const float first, const float second) {
    return fabsf(first - second) < 1e-3f;
}

/// A body off its model's middle, turned a quarter, and made larger, with a margin that is not.
static void test_turned() {
    constexpr float min[3] = {-1.0f, 0.0f, -2.0f};
    constexpr float max[3] = {1.0f, 3.0f, 4.0f};
    // the model's x is the world's z, its z the world's -x; 2 times as large; at 100, 10, 200
    const float matrix[4][4] = {{0, 0, 2, 0}, {0, 2, 0, 0}, {-2, 0, 0, 0}, {100, 10, 200, 1}};
    float low[3];
    float high[3];
    CHECK(wsmod_body_box(min, max, matrix, 1.0f, low, high));
    CHECK(same(low[0], 91.0f) && same(high[0], 105.0f));
    CHECK(same(low[1], 9.0f) && same(high[1], 17.0f));
    CHECK(same(low[2], 197.0f) && same(high[2], 203.0f));
}

/// Turned by an eighth it takes more room.
static void test_aslant() {
    constexpr float min[3] = {-1.0f, 0.0f, -1.0f};
    constexpr float max[3] = {1.0f, 2.0f, 1.0f};
    const float half_root = sqrtf(0.5f);
    const float matrix[4][4] = {
            {half_root, 0, -half_root, 0}, {0, 1, 0, 0}, {half_root, 0, half_root, 0},
            {0, 0, 0, 1}
        };
    float low[3];
    float high[3];
    CHECK(wsmod_body_box(min, max, matrix, 0.0f, low, high));
    CHECK(same(low[0], -2.0f * half_root) && same(high[0], 2.0f * half_root) && same(high[2], 2.0f * half_root) &&
        same(high[1], 2.0f));
}

/// What is not a box is told, and nothing is written.
static void test_none() {
    const float matrix[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    constexpr float zero[3] = {};
    constexpr float one[3] = {1.0f, 1.0f, 1.0f};
    const float odd[3] = {1.0f, NAN, 1.0f};
    const float endless[3] = {1.0f, INFINITY, 1.0f};
    float low[3] = {7.0f, 7.0f, 7.0f};
    float high[3] = {7.0f, 7.0f, 7.0f};
    CHECK(!wsmod_body_box(zero, zero, matrix, 1.0f, low, high));
    CHECK(!wsmod_body_box(one, zero, matrix, 1.0f, low, high));
    CHECK(!wsmod_body_box(zero, odd, matrix, 1.0f, low, high));
    CHECK(!wsmod_body_box(zero, endless, matrix, 1.0f, low, high));
    CHECK(low[0] == 7.0f && high[2] == 7.0f);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_turned();
    test_aslant();
    test_none();
    return check_report();
}
