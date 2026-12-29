// bone_matrix - a bone's matrix from its turn, size, and place. Pure C with SSE (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BONE_MATRICES_BONE_MATRIX_H
#define WSMOD_BONE_MATRICES_BONE_MATRIX_H

#include <stddef.h>
#include <stdint.h>

/// Where a bone keeps them, build 16042; a bone starts at a multiple of 16.
constexpr size_t WSMOD_BONE_MADE = 0x18; ///< 1 (32 bits) once its matrix is worked out.
constexpr size_t WSMOD_BONE_SIZE = 0x20; ///< How much larger along x, y, and z; a fourth number says nothing.
constexpr size_t WSMOD_BONE_TURN = 0xa0; ///< Its turn, a quaternion: x, y, z, w.
constexpr size_t WSMOD_BONE_PLACE = 0xe0; ///< Its place: x, y, z; a fourth number says nothing.
constexpr size_t WSMOD_BONE_MATRIX = 0x120; ///< The matrix: four rows of four floats, the place in the last.

/// Call to work a bone's matrix out, as the game's FUN_1402f13d0 does: the same to the last bit.
///
/// @param bone  The bone, at a multiple of 16.
void wsmod_bone_matrix_make(uint8_t* bone);

#endif
