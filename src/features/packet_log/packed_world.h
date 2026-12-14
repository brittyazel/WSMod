// packed_world - the client's bundle packet
//
// The client sends most of its messages inside a packet numbered 0x038c: five bits the game fills with 11 or 19, then
// padding to a byte, then a 32-bit length that counts itself, then one inner message (its own number and payload).
// This reads that frame so the inner message can be logged. Pure byte handling, tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PACKED_WORLD_H
#define WSMOD_PACKED_WORLD_H

#include <stddef.h>
#include <stdint.h>

/// The number of the bundle packet.
constexpr uint16_t WSMOD_PACKED_WORLD_NUMBER = 0x038c;

/// Call to read the inner message out of a bundle packet.
///
/// @param body         The packet after its two-byte number.
/// @param size         Its length in bytes.
/// @param number       Receives the inner message's number.
/// @param payload      Receives a pointer into `body` at the inner payload.
/// @param payload_size Receives the inner payload's length in bytes.
/// @return False if the frame is too short, the length field disagrees with the bytes there, or the inner message has
///         no number; the outputs are then not to be used.
[[nodiscard]] bool wsmod_packed_world_unwrap(const uint8_t* body, size_t size, uint16_t* number,
                                             const uint8_t** payload, size_t* payload_size);

#endif
