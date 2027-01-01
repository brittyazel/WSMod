// fold.c - see fold.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "fold.h"

#include "../../platform/game/picture_light.h"

#include <math.h>

/// By so many times the last part of the way light has come so near to the brightest that no more of it shows: e^-6.
static constexpr float NO_MORE_SHOWS = 6.0f;

/// A light's place in the picture's steps.
///
/// @param light  The light, white being 1.
/// @return It.
static float step_of(const float light) {
    return powf(light, 1.0f / WSMOD_PICTURE_POWER);
}

/// Light in proportion up to where the monitor is shown it as it is. For a picture that ends at white all three are 1:
/// nothing is folded.
WSModFold wsmod_fold_for(const float brightest) {
    const float past = brightest - 1.0f;
    const float left_alone = past * WSMOD_PICTURE_LEFT_ALONE;
    const WSModFold fold = {
            .slope = 1.0f / step_of(brightest),
            .from = step_of(1.0f + left_alone),
            .to = step_of(1.0f + left_alone + (past - left_alone) * NO_MORE_SHOWS),
        };
    return fold;
}
