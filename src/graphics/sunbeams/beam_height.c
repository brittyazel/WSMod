// beam_height.c - see beam_height.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "beam_height.h"

#include <math.h>

static constexpr float DEGREES = 180.0f / 3.14159265f;
static constexpr float NONE_AT = 27.0f;
static constexpr float FULL_AT = 38.0f;

/// By the angle, with no corner at either end.
float wsmod_beam_height_share(const float up) {
    const float height = asinf(fmaxf(fminf(up, 1.0f), -1.0f)) * DEGREES;
    const float share = fmaxf(fminf((height - NONE_AT) / (FULL_AT - NONE_AT), 1.0f), 0.0f);
    return share * share * (3.0f - 2.0f * share);
}
