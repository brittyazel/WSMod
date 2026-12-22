// near_characters - where the characters drawn into the shadow map are, and which are near the player
// (see near_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "near_characters.h"

#include <math.h>

/// The dot product of a matrix row and a point.
///
/// @param row    The row.
/// @param point  The point, with w.
/// @return row . point.
static float dot4(const float row[4], const float point[4]) {
    return row[0] * point[0] + row[1] * point[1] + row[2] * point[2] + row[3] * point[3];
}

/// Takes the first bone's translation (the model's origin) through the draw's matrix to the map's uv and depth, then
/// back through the inverse of the lighting's rows 11-13 (view space to the map) into view space.
bool wsmod_near_characters_view(const float light[4][4], const float bone[3][4], const float rows[4][4],
                                float view[3]) {
    // where bone 0 takes the model's origin, then into the map's clip space and on to its uv and depth (the viewport
    // maps clip x -1..1 to u 0..1, and clip y 1..-1 to v 0..1)
    const float origin[4] = {bone[0][3], bone[1][3], bone[2][3], 1.0f};
    const float w = dot4(light[3], origin);
    if (!(fabsf(w) > 1e-12f)) {
        return false;
    }
    const float map[3] = {
            dot4(light[0], origin) / w * 0.5f + 0.5f,
            0.5f - dot4(light[1], origin) / w * 0.5f,
            dot4(light[2], origin) / w,
        };
    // map = R . view + t, with R the rows' first three columns and t their fourth: view = R^-1 (map - t)
    const float d[3] = {map[0] - rows[0][3], map[1] - rows[1][3], map[2] - rows[2][3]};
    const float (*r)[4] = rows;
    const float c00 = r[1][1] * r[2][2] - r[1][2] * r[2][1];
    const float c01 = r[1][2] * r[2][0] - r[1][0] * r[2][2];
    const float c02 = r[1][0] * r[2][1] - r[1][1] * r[2][0];
    const float det = r[0][0] * c00 + r[0][1] * c01 + r[0][2] * c02;
    if (!(fabsf(det) > 1e-20f)) {
        return false;
    }
    // the inverse is the adjugate (the transposed cofactors) over the determinant
    const float inverse[3][3] = {
            {c00, r[0][2] * r[2][1] - r[0][1] * r[2][2], r[0][1] * r[1][2] - r[0][2] * r[1][1]},
            {c01, r[0][0] * r[2][2] - r[0][2] * r[2][0], r[0][2] * r[1][0] - r[0][0] * r[1][2]},
            {c02, r[0][1] * r[2][0] - r[0][0] * r[2][1], r[0][0] * r[1][1] - r[0][1] * r[1][0]},
        };
    for (int i = 0; i < 3; i++) {
        view[i] = (inverse[i][0] * d[0] + inverse[i][1] * d[1] + inverse[i][2] * d[2]) / det;
        if (!isfinite(view[i])) {
            return false;
        }
    }
    return true;
}

/// The nearest body inside the box around the screen's middle (see near_characters.h), or -1.
int wsmod_near_characters_player(const float (*views)[3], const size_t count) {
    int best = -1;
    float best_distance = 0;
    for (size_t i = 0; i < count; i++) {
        const float* v = views[i];
        if (fabsf(v[0]) > WSMOD_NEAR_CHARACTERS_LATERAL_M || fabsf(v[1]) > WSMOD_NEAR_CHARACTERS_VERTICAL_M ||
            v[2] >= 1.0f) {
            continue;
        }
        const float distance = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (best < 0 || distance < best_distance) {
            best = (int)i;
            best_distance = distance;
        }
    }
    return best;
}

/// The distance squared less its part along the rays.
bool wsmod_near_characters_shades(const float view[3], const float centre[3], const float sunward[3],
                                  const float radius_m) {
    float apart_squared = 0.0f;
    float along = 0.0f;
    float length_squared = 0.0f;
    for (int i = 0; i < 3; i++) {
        const float apart = view[i] - centre[i];
        apart_squared += apart * apart;
        along += apart * sunward[i];
        length_squared += sunward[i] * sunward[i];
    }
    return apart_squared - along * along / length_squared <= radius_m * radius_m;
}
