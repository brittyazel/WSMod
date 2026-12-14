// packed_world.c - read the inner message of a bundle packet
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "packed_world.h"

/// Checks the length field against the bytes present, then hands back the inner number and payload.
bool wsmod_packed_world_unwrap(const uint8_t* body, const size_t size, uint16_t* number, const uint8_t** payload,
                               size_t* payload_size) {
    // 1 byte holding the five bits, 4 bytes of length, 2 bytes of inner number
    if (size < 1 + 4 + 2) {
        return false;
    }
    const uint32_t length = (uint32_t)body[1] | (uint32_t)body[2] << 8 | (uint32_t)body[3] << 16 |
        (uint32_t)body[4] << 24;
    // the length counts its own four bytes and the inner message, and must fit what was sent
    if (length < 4 + 2 || (size_t)length > size - 1) {
        return false;
    }
    *number = (uint16_t)(body[5] | body[6] << 8);
    *payload = body + 7;
    *payload_size = length - 4 - 2;
    return true;
}
