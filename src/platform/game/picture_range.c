// picture_range.c - see picture_range.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "picture_range.h"

static bool g_past_white;

/// Kept for the frame.
void wsmod_picture_range_set(const bool past_white) {
    g_past_white = past_white;
}

/// As it was set.
bool wsmod_picture_range_past_white() {
    return g_past_white;
}
