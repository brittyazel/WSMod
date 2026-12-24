// sky_variants - the game's sky-light shaders that apply ambient occlusion, for the draws made with one that does not
//
// LightSunSkyPS comes in pairs of variants: the odd one multiplies the sky light by the G-buffer's alpha, the even one
// is the same shader without the multiply. The game picks the even one for its light volumes, for the clutter round
// and, as the camera moves, for more of the screen, so the occlusion would come and go. So each even variant drawn
// while the occlusion is in the alpha is drawn with its odd partner instead. The partner is the game's own shader when
// it has made it; otherwise it is made from the next variant in the .sho file, which the game holds in memory and which
// sits right after the even one's bytecode (it is used only if it is readable and its checksum is the partner's).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_VARIANTS_H
#define WSMOD_SKY_VARIANTS_H

#include "../../platform/game/lighting_shaders.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Call when the game has made a LightSunSkyPS variant, on whichever thread does: keeps an odd one, and makes an even
/// one's partner.
///
/// @param device    The game's device.
/// @param bytecode  The bytecode the game passed to CreatePixelShader, in its copy of the .sho file.
/// @param size      Its size in bytes.
/// @param variant   Its variant number, 0 to WSMOD_SUN_VARIANTS - 1.
/// @param shader    The shader the device made from it.
void wsmod_sky_variants_made(ID3D11Device* device, const void* bytecode, SIZE_T size, int variant,
                             ID3D11PixelShader* shader);

/// Call, on the thread that renders, at a draw with an even variant while the occlusion is in the alpha. Logs once for
/// each variant whose partner is missing, and once at the first partner given.
///
/// @param variant  The even variant.
/// @return Its odd partner (no reference for the caller), or nullptr if there is none.
[[nodiscard]] ID3D11PixelShader* wsmod_sky_variants_partner(int variant);

#endif
