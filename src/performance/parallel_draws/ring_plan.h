// ring_plan - where the next constants go in a copy's ring of constant buffers. Pure C (host-testable).
//
// A copy of the renderer writes its constants into a ring of dynamic constant buffers of
// WSMOD_RING_BUFFER_CONSTANTS constants each, bound with VS/PSSetConstantBuffers1 at an offset. D3D11.1 wants that
// offset and the count bound to be multiples of 16 constants (256 bytes), as the game's own pool rounds them.
// A request that does not fit what is left of the current buffer starts the next one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RING_PLAN_H
#define WSMOD_PARALLEL_DRAWS_RING_PLAN_H

#include <stdint.h>

/// The constants in one buffer of the ring: 64 KB, the most one binding can show a shader.
#define WSMOD_RING_BUFFER_CONSTANTS 4096u
/// The unit that offsets and counts are rounded to, in constants.
#define WSMOD_RING_ALIGN_CONSTANTS 16u

/// Where a request goes.
typedef struct {
    uint32_t buffer; ///< The buffer in the ring.
    uint32_t first; ///< Its first constant there (a multiple of 16).
    uint32_t count; ///< How many constants it binds (a multiple of 16).
    bool new_buffer; ///< It did not fit, so it starts the next buffer.
} WSModRingSpot;

/// Call to place `bytes` of constants after what the ring holds already.
///
/// @param buffer  The buffer being filled.
/// @param used    Constants already used in it.
/// @param bytes   The size the game asks for, in bytes.
/// @param out     Receives where it goes.
/// @return False if `bytes` is 0 or more than one buffer holds.
[[nodiscard]] bool wsmod_ring_place(uint32_t buffer, uint32_t used, uint64_t bytes, WSModRingSpot* out);

#endif
