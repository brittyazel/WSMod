// test_model_sizes.c - host unit tests of `lod`'s `model_sizes`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/model_sizes.h"

/// A model is known once it was noted, however its name is written, also one that has no size.
static void test_known() {
    float radius = 0.0f;
    const uint64_t sign = wsmod_model_mark(u"Art\\Sign_001.m3");
    CHECK(sign != 0 && sign == wsmod_model_mark(u"art\\sign_001.M3"));
    CHECK(sign != wsmod_model_mark(u"art\\sign_010.m3"));
    CHECK(!wsmod_model_radius(sign, &radius));
    wsmod_model_radius_note(sign, 23.0f);
    CHECK(wsmod_model_radius(sign, &radius) && radius == 23.0f);
    wsmod_model_radius_note(sign, 0.0f);
    CHECK(wsmod_model_radius(sign, &radius) && radius == 0.0f);
}

/// More than there is room for, all with the same few places: each is known right after, and those of late still are.
static void test_many() {
    float radius;
    for (uint64_t i = 1; i <= 10000; i++) {
        wsmod_model_radius_note(i * 512, (float)i);
        CHECK(wsmod_model_radius(i * 512, &radius) && radius == (float)i);
    }
    for (uint64_t i = 9900; i <= 10000; i++) {
        CHECK(wsmod_model_radius(i * 512, &radius) && radius == (float)i);
    }
    CHECK(!wsmod_model_radius(512, &radius));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_known();
    test_many();
    return check_report();
}
