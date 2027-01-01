// hdr_capture - what the picture shown in HDR holds: for debug_tune, to balance it by what is there
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_CAPTURE_H
#define WSMOD_LIGHTING_HDR_CAPTURE_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call in each frame: logs every few seconds how much of the picture is past white, and its brightest; and writes it
/// into wsmod\hdr_picture.raw when an empty file wsmod\hdr_capture is there, which goes. Both wait for the graphics
/// card, which is a hitch.
///
/// @param device   The game's device.
/// @param context  Its immediate context.
/// @param picture  The picture: 16-bit floats, four a pixel.
void wsmod_hdr_capture_frame(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* picture);

#endif
