// handover.c - see handover.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "handover.h"

#include <math.h>
#include <string.h>

/// The cosine of the widest turn that is followed at once: 3 degrees.
static constexpr float SAME_LIGHT = 0.99863f;

/// Out, over, and up again.
float wsmod_handover_step(WSModHandover* handover, const float wanted[3], const float seconds) {
    const float share = fmaxf(seconds, 0.0f) / WSMOD_HANDOVER_SECONDS;
    if (!handover->begun) {
        handover->begun = true;
        handover->up = 1.0f;
        memcpy(handover->to_light, wanted, sizeof handover->to_light);
    }
    const float* now = handover->to_light;
    const float cosine = now[0] * wanted[0] + now[1] * wanted[1] + now[2] * wanted[2];
    if (cosine >= SAME_LIGHT) {
        memcpy(handover->to_light, wanted, sizeof handover->to_light);
        handover->up = fminf(handover->up + share, 1.0f);
    }
    else {
        handover->up = fmaxf(handover->up - share, 0.0f);
        if (handover->up <= 0.0f) {
            memcpy(handover->to_light, wanted, sizeof handover->to_light);
        }
    }
    const float up = handover->up;
    return up * up * (3.0f - 2.0f * up);
}
