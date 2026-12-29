// lit_copy - a copy of a lighting round's lit image, from before the round's light
//
// The occlusion is drawn over the light a round added, so what was in the image before has to be known (ssao.c).
//
// Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIT_COPY_H
#define WSMOD_LIT_COPY_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once the game has its device; nothing is made yet.
///
/// @param device  The device.
void wsmod_lit_copy_device_made(ID3D11Device* device);

/// Call before a round's light to copy its lit image as it is now. The copy's texture is made again only when the
/// image's size or format changes (the scene's and the clutter's are alike, so they share it).
///
/// @param context  The game's immediate context.
/// @param lit      The lit image's target.
/// @return A view on the copy, this module's and good until the next call; nullptr if it cannot be copied (logged
///         once).
[[nodiscard]] ID3D11ShaderResourceView* wsmod_lit_copy_take(ID3D11DeviceContext* context, ID3D11RenderTargetView* lit);

#endif
