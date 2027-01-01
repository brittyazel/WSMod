// cmaa2_passes - CMAA2's shaders and buffers, and its passes on the game's picture
//
// CMAA2 (Intel, 2018) works in compute shaders: it lists the pixels at edges, looks along each edge for its shape, and
// writes only the pixels that change. All on the thread that renders; what it needs is made at the first picture, and
// again when its size changes.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_PASSES_H
#define WSMOD_CMAA2_PASSES_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// Call when the game makes its device.
///
/// @param device    The device.
/// @param context1  The immediate context's ID3D11DeviceContext1, or nullptr.
void wsmod_cmaa2_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1);

/// Call to work out the smoothed picture. What the game has bound is put back.
///
/// @param context  The immediate context.
/// @param picture  The picture.
/// @param width    Its width, in pixels.
/// @param height   Its height.
/// @param brightest  How bright the monitor shows it, white being 1 (game/picture_range); 1: it ends at white.
/// @param steps      How many steps a color has in what the result is drawn into, if they are so few that they
///                   show; 0: more.
/// @return False if something could not be made (logged once).
[[nodiscard]] bool wsmod_cmaa2_passes_work_out(ID3D11DeviceContext* context, ID3D11ShaderResourceView* picture,
                                               UINT width, UINT height, float brightest, UINT steps);

/// Call after that to get at it.
///
/// @return The smoothed picture, folded (fold.h); its alpha says nothing.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_cmaa2_passes_result();

/// Call after wsmod_cmaa2_passes_work_out, before a draw of the game's that covers its target pixel for pixel with the
/// picture bound at t0: binds what it is to show.
///
/// @param context  The immediate context.
/// @param result   What that is: wsmod_cmaa2_passes_result, or what became of it.
/// @param soft     The first of the two: small things that stand out are softened then.
/// @return The pixel shader to make the draw with. wsmod_cmaa2_passes_unbind is due after it.
[[nodiscard]] ID3D11PixelShader* wsmod_cmaa2_passes_bind(ID3D11DeviceContext* context,
                                                         ID3D11ShaderResourceView* result, bool soft);

/// Call after that draw: puts back what was bound.
///
/// @param context  The immediate context.
void wsmod_cmaa2_passes_unbind(ID3D11DeviceContext* context);

#endif
