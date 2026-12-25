// fxaa_shaders - which of the game's shaders are its FXAA
//
// The game has them in Shaders\FxaaPS.ps_4_0.sho (build 16042), 24 in all: one for each level of its setting and some
// ways to draw. Told by their checksums. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_FXAA_SHADERS_H
#define WSMOD_CMAA2_FXAA_SHADERS_H

#include <stddef.h>

/// Call when the game makes a pixel shader.
///
/// @param bytecode  Its bytecode. May be nullptr.
/// @param size      Its size in bytes.
/// @return True for one of the 18 that smooth the picture; false for the six that show FXAA's edges (6 to 11), and for
///         any other shader.
[[nodiscard]] bool wsmod_cmaa2_is_fxaa(const void* bytecode, size_t size);

#endif
