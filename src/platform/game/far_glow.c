// far_glow.c - see far_glow.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_glow.h"

static constexpr WSModFarGlow AS_IT_IS = {.times = 1.0f};
static WSModFarGlow g_glow = AS_IT_IS;

/// Kept until the next.
void wsmod_far_glow_set(const WSModFarGlow* glow) {
    g_glow = glow ? *glow : AS_IT_IS;
}

/// As it was set.
WSModFarGlow wsmod_far_glow() {
    return g_glow;
}
