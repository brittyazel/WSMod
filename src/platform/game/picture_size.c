// picture_size.c - see picture_size.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "picture_size.h"

#include <math.h>

/// The least and the most of the screen's size that the game draws at (lod.renderTargetScale: 0.5 to 1 in its options).
static constexpr float LEAST = 0.45f;
static constexpr float MOST = 2.05f;

/// As high as its width says, to the pixel either way that comes of rounding.
bool wsmod_picture_is_screens(const uint32_t width, const uint32_t height, const uint32_t screen_width,
                              const uint32_t screen_height) {
    if (screen_width == 0 || screen_height == 0) {
        return false;
    }
    const float scale = (float)width / (float)screen_width;
    return scale >= LEAST && scale <= MOST && fabsf((float)height - (float)screen_height * scale) <= 1.5f;
}
