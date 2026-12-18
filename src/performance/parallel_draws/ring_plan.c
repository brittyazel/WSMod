// ring_plan.c - placing constants in a copy's ring (see ring_plan.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ring_plan.h"

/// Rounds the size up to whole constants, then to 16 of them, and starts the next buffer when it would not fit.
bool wsmod_ring_place(const uint32_t buffer, const uint32_t used, const uint64_t bytes, WSModRingSpot* out) {
    if (bytes == 0 || bytes > (uint64_t)WSMOD_RING_BUFFER_CONSTANTS * 16) {
        return false;
    }
    const uint32_t constants = (uint32_t)((bytes + 15) / 16);
    const uint32_t count = (constants + WSMOD_RING_ALIGN_CONSTANTS - 1) / WSMOD_RING_ALIGN_CONSTANTS *
        WSMOD_RING_ALIGN_CONSTANTS;
    const bool fits = used + count <= WSMOD_RING_BUFFER_CONSTANTS;
    const WSModRingSpot spot = {
            .buffer = fits ? buffer : buffer + 1,
            .first = fits ? used : 0,
            .count = count,
            .new_buffer = !fits,
        };
    *out = spot;
    return true;
}
