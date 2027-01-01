// hdr_output - the finished frame in HDR
//
// The game draws its frame into the swap chain's buffer, 8 bits a color. This gives it a 16-bit float picture of ours
// to draw into instead, which also holds what is past white, and has the swap chain made with 10 bits a color. Before a
// frame is shown our shader (hdr.hlsl) draws the picture into the swap chain: as light in HDR10 on a monitor that is in
// HDR, or else as it is. Both can change while the game runs, as only the swap chain's color space does.
//
// The renderer's object for the window holds the texture and the view the game draws into, made by FUN_14029dec0 (build
// 16042) unless they are there already; so they are put there just before it runs, and the game releases them as its
// own. FUN_1402ad410 copies from that texture into pictures of 8 bits, as for a screenshot: it is given one.
//
// HDR10 and not Windows' scRGB: DXVK takes scRGB on any monitor and then shows it far too bright, and of HDR10 alone it
// says whether it can be shown. A game in exclusive full screen is left as it is: its swap chain is of the old kind,
// which cannot show HDR.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_OUTPUT_H
#define WSMOD_LIGHTING_HDR_OUTPUT_H

#include "options.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call from the feature's apply, if HDR is asked for: hooks how the window's buffers are made.
///
/// @return False if the game's code is not known or cannot be hooked (logged): frames are shown as the game does.
[[nodiscard]] bool wsmod_hdr_output_install();

/// Call when the game makes its device, before its window.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
void wsmod_hdr_output_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call when it makes another: the swap chains of that one are left as they are.
void wsmod_hdr_output_device_lost();

/// Call before each frame is shown: draws it into the swap chain, if that is one of ours.
///
/// @param swap_chain  The swap chain.
/// @param options     The settings.
/// @param off         Show it without HDR for now.
void wsmod_hdr_output_show(IDXGISwapChain* swap_chain, const WSModLightingOptions* options, bool off);

/// Call to know how bright frames are shown now, so that the picture is to keep what is past white.
///
/// @return The brightest light the monitor is given, white being 1; 1 without HDR.
[[nodiscard]] float wsmod_hdr_output_brightest();

#endif
