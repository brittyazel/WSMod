// lighting_shaders - which of the game's pixel shaders draw its lighting
//
// The ssao feature needs to know when the game lights the scene: the occlusion goes on the lit image when the last
// lighting draw is done. The game's shaders are told apart by their DXBC checksum (bytes 4-19 of the bytecode),
// which is the same for every copy of the game. Pure data and a lookup, so it is tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_SHADERS_H
#define WSMOD_LIGHTING_SHADERS_H

#include <stddef.h>
#include <stdint.h>

/// What a pixel shader does in the lighting round.
typedef enum {
    WSMOD_LIGHTING_NONE = 0, // not a lighting shader
    WSMOD_LIGHTING_FILL, // FillPS: marks a light's volume in the stencil, writes nothing
    WSMOD_LIGHTING_SUN, // LightSunSkyPS variants 0-47: sun and sky, from a depth that is already linear
    WSMOD_LIGHTING_SUN_DEPTH, // LightSunSkyPS variants 48-95: the same from the hardware depth; their cb0 holds the
    // camera (cb0[0] pixel to uv, cb0[1] uv to view ray, cb0[2] depth to distance)
    WSMOD_LIGHTING_POINT, // LightPS: a light in a volume
} WSModLightingRole;

/// The role of a pixel shader, from its bytecode.
///
/// @param bytecode  The DXBC bytecode the game passed to CreatePixelShader. May be NULL.
/// @param size      Its size in bytes.
/// @return WSMOD_LIGHTING_NONE for anything that is not one of the game's lighting shaders, or too short to be DXBC.
[[nodiscard]] WSModLightingRole wsmod_lighting_role(const void* bytecode, size_t size);

#endif
