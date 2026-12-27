// beam_height.c - see beam_height.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "beam_height.h"

#include <math.h>

static constexpr float DEGREES = 180.0f / 3.14159265f;
static constexpr float NONE_AT = 27.0f;
static constexpr float FULL_AT = 38.0f;
/// How slowly the player's height is followed, and how far off it can be.
static constexpr float FOLLOW_SECONDS = 1.5f;
static constexpr float FOLLOW_MOST_M = 20.0f;

/// By the angle, with no corner at either end.
float wsmod_beam_height_share(const float up) {
    const float height = asinf(fmaxf(fminf(up, 1.0f), -1.0f)) * DEGREES;
    const float share = fmaxf(fminf((height - NONE_AT) / (FULL_AT - NONE_AT), 1.0f), 0.0f);
    return share * share * (3.0f - 2.0f * share);
}

/// The gap closes by the same share in the same time, whatever the frame rate.
float wsmod_beam_height_follow(const float followed, const float feet, const float seconds) {
    if (!isfinite(followed)) {
        return feet;
    }
    const float nearer = followed + (feet - followed) * (1.0f - expf(-seconds / FOLLOW_SECONDS));
    return fminf(fmaxf(nearer, feet - FOLLOW_MOST_M), feet + FOLLOW_MOST_M);
}
