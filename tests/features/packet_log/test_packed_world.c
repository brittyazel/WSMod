// test_packed_world.c - host unit tests of `packet_log`'s `packed_world`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/packet_log/packed_world.h"
#include <stdint.h>

/// The client's bundle frame, taken from a real capture, and frames that lie about their length.
static void test_packed_world() {
    constexpr uint8_t real[] = {0x13, 0x08, 0x00, 0x00, 0x00, 0x2d, 0x08, 0x01, 0x00};
    uint16_t number = 0;
    const uint8_t* payload = nullptr;
    size_t size = 99;
    CHECK(wsmod_packed_world_unwrap(real, sizeof real, &number, &payload, &size));
    CHECK(number == 0x082d && payload == real + 7 && size == 2);
    // a message with no payload
    constexpr uint8_t empty[] = {0x0b, 0x06, 0x00, 0x00, 0x00, 0xe0, 0x07};
    CHECK(wsmod_packed_world_unwrap(empty, sizeof empty, &number, &payload, &size) && number == 0x07e0 && size == 0);
    // longer packet than the length says: the extra bytes are ignored
    constexpr uint8_t extra[] = {0x13, 0x06, 0x00, 0x00, 0x00, 0x01, 0x00, 0xaa, 0xbb};
    CHECK(wsmod_packed_world_unwrap(extra, sizeof extra, &number, &payload, &size) && size == 0);
    // too short, length too small, length larger than the bytes sent
    CHECK(!wsmod_packed_world_unwrap(real, 6, &number, &payload, &size));
    constexpr uint8_t small[] = {0x13, 0x05, 0x00, 0x00, 0x00, 0x2d, 0x08};
    CHECK(!wsmod_packed_world_unwrap(small, sizeof small, &number, &payload, &size));
    constexpr uint8_t big[] = {0x13, 0x09, 0x00, 0x00, 0x00, 0x2d, 0x08, 0x01, 0x00};
    CHECK(!wsmod_packed_world_unwrap(big, sizeof big, &number, &payload, &size));
    constexpr uint8_t huge[] = {0x13, 0xff, 0xff, 0xff, 0xff, 0x2d, 0x08, 0x01, 0x00};
    CHECK(!wsmod_packed_world_unwrap(huge, sizeof huge, &number, &payload, &size));
}

/// Runs test_packed_world.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_packed_world();
    return check_report();
}
