// shader_scan - what a compiled shader declares, read from its DXBC bytecode
//
// The game's only pixel shaders that read a shadow map are the LightSunSkyPS variants that declare a comparison
// sampler (found by scanning every shader in its .sho files), so a shader is recognised by that declaration as it is
// made, without a table of checksums. Pure, so it is tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADER_SCAN_H
#define WSMOD_SHADER_SCAN_H

#include <stdbool.h>
#include <stddef.h>

/// Whether the shader declares a comparison sampler (dcl_sampler ..., mode_comparison) in its SHDR or SHEX chunk.
///
/// @param bytecode  DXBC bytecode. May be NULL.
/// @param size      Its size in bytes.
/// @return False for anything that is not well-formed DXBC, or has no such declaration.
[[nodiscard]] bool wsmod_shader_scan_compares(const void* bytecode, size_t size);

#endif
