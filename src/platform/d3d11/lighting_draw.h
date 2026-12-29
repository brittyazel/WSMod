// lighting_draw - what the game's sun and sky lighting draws are made with
//
// A draw with LightSunSkyPS lights the whole picture by the game's hardware depth, which it reads as t3. The water's
// (its depth is another texture) and a portrait's (a corner of the picture) are drawn with the same shader. These tell
// them apart.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_LIGHTING_DRAW_H
#define WSMOD_D3D11_LIGHTING_DRAW_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call at a lighting draw to get its t3, if that is the hardware depth: a single-sample texture made to be a depth
/// target.
///
/// @param context  The immediate context.
/// @param desc     Receives what the depth's texture is like. May be nullptr.
/// @return Its view, with a reference; nullptr if t3 is empty or something else.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_lighting_draw_depth(ID3D11DeviceContext* context,
                                                                  D3D11_TEXTURE2D_DESC* desc);

/// Call to know whether the draw covers a picture: whether its first viewport does (the game's are half a pixel off).
///
/// @param context  The immediate context.
/// @param width    The picture's width, in pixels.
/// @param height   Its height.
/// @return True if it does, to within a pixel.
[[nodiscard]] bool wsmod_lighting_draw_covers(ID3D11DeviceContext* context, UINT width, UINT height);

#endif
