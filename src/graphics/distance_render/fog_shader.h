// fog_shader - telling the shaders apart that lay the haze over the lit world
//
// The draws with them are the last of a scene's lighting: right after them the world can be blended into the far land.
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_FOG_SHADER_H
#define WSMOD_DISTANCE_RENDER_FOG_SHADER_H

#include <stddef.h>

/// Call to know whether some bytecode is one of FogPS's variants with haze by distance (build 16042).
///
/// @param bytecode  The bytecode the game passed to CreatePixelShader. May be nullptr.
/// @param size      Its size in bytes.
/// @return True if so.
[[nodiscard]] bool wsmod_is_fog_shader(const void* bytecode, size_t size);

#endif
