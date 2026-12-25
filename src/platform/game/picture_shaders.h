// picture_shaders - which of the game's shaders read a frame's finished light
//
// Once the world is lit the game reads that light twice (build 16042): for the bloom's first step, and in the last
// colour pass, which makes the picture of it. Told by their checksums, from the game's .ps_4_0.sho files. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_PICTURE_SHADERS_H
#define WSMOD_GAME_PICTURE_SHADERS_H

#include <stddef.h>

/// The shaders.
typedef enum {
    WSMOD_PICTURE_NONE = -1,
    WSMOD_PICTURE_WORLD, ///< WorldPS#0, the last colour pass.
    WSMOD_PICTURE_WORLD_GRADED, ///< WorldPS#1, with a colour-grading table.
    WSMOD_PICTURE_BLOOM, ///< Downsample1_2PS#1, the bloom's first step.
} WSModPictureShader;

/// Call when the game makes a pixel shader.
///
/// @param bytecode  Its bytecode. May be nullptr.
/// @param size      Its size in bytes.
/// @return Which it is; WSMOD_PICTURE_NONE for another.
[[nodiscard]] WSModPictureShader wsmod_picture_shader(const void* bytecode, size_t size);

#endif
