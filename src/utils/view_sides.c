// view_sides.c - see view_sides.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "view_sides.h"

#include <math.h>

/// Each side is where a place's share of the screen, or that the other way around, is all of its depth; the last one
/// where it has no depth.
void wsmod_view_sides(const float to_clip[4][4], WSModViewSides* out) {
    static constexpr size_t ACROSS[WSMOD_VIEW_SIDES] = {0, 0, 1, 1, 0};
    static constexpr float SIGNS[WSMOD_VIEW_SIDES] = {1.0f, -1.0f, 1.0f, -1.0f, 0.0f};
    float* const parts[4] = {out->x, out->y, out->z, out->start};
    for (size_t i = 0; i < WSMOD_VIEW_SIDES; i++) {
        float side[4];
        for (size_t part = 0; part < 4; part++) {
            side[part] = to_clip[3][part] + SIGNS[i] * to_clip[ACROSS[i]][part];
        }
        const float length = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        for (size_t part = 0; part < 4; part++) {
            parts[part][i] = side[part] / length;
        }
    }
}
