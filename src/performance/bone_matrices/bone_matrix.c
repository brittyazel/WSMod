// bone_matrix.c - see bone_matrix.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "bone_matrix.h"

#include <string.h>
#include <xmmintrin.h>

/// The usual matrix of a quaternion, each row by its size. The order of the sums is the game's: another rounds
/// otherwise. _mm_set_ps puts the numbers together in registers: nothing goes through memory on the way.
void wsmod_bone_matrix_make(uint8_t* bone) {
    float turn[4];
    float size[3];
    float place[3];
    memcpy(turn, bone + WSMOD_BONE_TURN, sizeof turn);
    memcpy(size, bone + WSMOD_BONE_SIZE, sizeof size);
    memcpy(place, bone + WSMOD_BONE_PLACE, sizeof place);
    const float x = turn[0];
    const float y = turn[1];
    const float z = turn[2];
    const float w = turn[3];
    const float x2 = x * 2.0f;
    const float y2 = y * 2.0f;
    const float z2 = z * 2.0f;
    const float xx = x * x2;
    const float yy = y * y2;
    const float zz = z * z2;
    const float xy = x * y2;
    const float xz = x * z2;
    const float yz = y * z2;
    const float wx = w * x2;
    const float wy = w * y2;
    const float wz = w * z2;
    // _mm_set_ps takes the last number of a row first
    const __m128 along_x = _mm_set_ps(0.0f, xz - wy, xy + wz, 1.0f - yy - zz);
    const __m128 along_y = _mm_set_ps(0.0f, yz + wx, 1.0f - xx - zz, xy - wz);
    const __m128 along_z = _mm_set_ps(0.0f, 1.0f - xx - yy, yz - wx, xz + wy);
    float* const matrix = (float*)(bone + WSMOD_BONE_MATRIX);
    _mm_store_ps(matrix, _mm_mul_ps(along_x, _mm_set1_ps(size[0])));
    _mm_store_ps(matrix + 4, _mm_mul_ps(along_y, _mm_set1_ps(size[1])));
    _mm_store_ps(matrix + 8, _mm_mul_ps(along_z, _mm_set1_ps(size[2])));
    _mm_store_ps(matrix + 12, _mm_set_ps(1.0f, place[2], place[1], place[0]));
    static constexpr uint32_t MADE = 1;
    memcpy(bone + WSMOD_BONE_MADE, &MADE, sizeof MADE);
}
