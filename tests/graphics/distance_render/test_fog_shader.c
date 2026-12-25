// test_fog_shader.c - host unit tests of `distance_render`'s `fog_shader`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/fog_shader.h"

#include <stdint.h>
#include <string.h>

/// Runs the test: the first and the last of the known ones are found by their checksum's start, others are not.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const uint64_t known[] = {0x8fa893943c0a6746, 0x48a577abfe00c7df};
    for (size_t i = 0; i < 2; i++) {
        uint8_t bytecode[32] = "DXBC";
        memcpy(bytecode + 4, &known[i], sizeof known[i]);
        CHECK(wsmod_is_fog_shader(bytecode, sizeof bytecode));
        CHECK(!wsmod_is_fog_shader(bytecode, 11)); // too short to have one
        bytecode[11] ^= 1;
        CHECK(!wsmod_is_fog_shader(bytecode, sizeof bytecode));
    }
    CHECK(!wsmod_is_fog_shader(nullptr, 0));
    return check_report();
}
