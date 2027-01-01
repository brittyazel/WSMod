// picture_range.c - see picture_range.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "picture_range.h"

static float g_brightest = 1.0f;

/// Kept for the frame.
void wsmod_picture_range_set(const float brightest) {
    g_brightest = brightest > 1.0f ? brightest : 1.0f;
}

/// As it was set.
float wsmod_picture_range() {
    return g_brightest;
}
