// fog_patch - the game's haze measured along the ground instead of in every direction
//
// FogPS works out how much haze there is from how far a pixel is from the camera, so the top of a tall tree overhead
// disappears as something that far away on the ground does. This changes a copy of its code: the part of the way that
// goes straight up or down is taken out before the length is worked out, which makes the haze a cylinder round the
// player and not a ball. The way up is in the shader's constants already, for the edge of the drawn world. Only the
// variants with haze by distance are known here, by the start of their DXBC checksum. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_FOG_PATCH_H
#define WSMOD_LIGHTING_FOG_PATCH_H

#include <stddef.h>
#include <stdint.h>

/// How many of FogPS's variants have haze by distance.
#define WSMOD_FOG_VARIANTS 40

/// Call to know which of them some bytecode is.
///
/// @param bytecode  The bytecode the game passed to CreatePixelShader. May be nullptr.
/// @param size      Its size in bytes.
/// @return Its number, below WSMOD_FOG_VARIANTS, or -1 for any other shader.
[[nodiscard]] int wsmod_fog_variant(const void* bytecode, size_t size);

/// Call to make the changed copy.
///
/// @param bytecode  The bytecode of one of the variants.
/// @param size      Its size in bytes.
/// @param out_size  Receives the copy's size.
/// @return The copy, sealed; free it. nullptr if the code is not as expected, or memory ran out.
[[nodiscard]] void* wsmod_fog_patch(const void* bytecode, size_t size, size_t* out_size);

#endif
