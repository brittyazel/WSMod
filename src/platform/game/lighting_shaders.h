// lighting_shaders - which of the game's pixel shaders draw its lighting
//
// The features (ssao, lighting, light_probe) need to know when the game lights the scene, and which LightSunSkyPS variants apply
// the G-buffer's ambient occlusion. The game's shaders are told apart by their DXBC checksum (bytes 4-19 of the
// bytecode), which is the same for every copy of the game. Pure data and a lookup, so it is tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_LIGHTING_SHADERS_H
#define WSMOD_GAME_LIGHTING_SHADERS_H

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

/// How many variants LightSunSkyPS has. The odd ones multiply the sky light by the G-buffer's ambient occlusion
/// (t2.w); variant n & ~1 is the same shader without that multiply.
#define WSMOD_SUN_VARIANTS 96

/// One of the game's lighting shaders.
typedef struct {
    WSModLightingRole role;
    int variant; // for WSMOD_LIGHTING_SUN and WSMOD_LIGHTING_SUN_DEPTH: LightSunSkyPS's variant, 0-95; otherwise -1
} WSModLightingShader;

/// Which lighting shader some bytecode is.
///
/// @param bytecode  The DXBC bytecode the game passed to CreatePixelShader. May be nullptr.
/// @param size      Its size in bytes.
/// @return role WSMOD_LIGHTING_NONE (variant -1) for anything that is not one of the game's lighting shaders, or too
///         short to be DXBC.
[[nodiscard]] WSModLightingShader wsmod_lighting_shader(const void* bytecode, size_t size);

#endif
