// last_frame - the smoothed picture calmed by half of the last one
//
// What is smaller than a pixel comes and goes as the camera moves, and no single frame can tell. Here half of the last
// frame is mixed in, from where the camera's movement says each pixel was (view_motion), or from the same place on the
// screen where that fits better: the player's own character goes along with the camera. It is held to the colors
// around the pixel, so that what is not there any more leaves no ghost. More than half of it is little calmer, and
// blurs; but far away, where whole things are smaller than a pixel, a little more is kept and held less tightly, unless
// something near was there: each frame is kept with that in its alpha.
//
// All on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_LAST_FRAME_H
#define WSMOD_CMAA2_LAST_FRAME_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// What a frame is mixed with the last one by.
typedef struct {
    ID3D11ShaderResourceView* picture; ///< The smoothed picture.
    ID3D11ShaderResourceView* drawn; ///< The picture as the game drew it; only read if it goes past white.
    ID3D11ShaderResourceView* depth; ///< The world's depth, as large as that.
    float depth_of[2]; ///< WSModSeen's.
    UINT width; ///< In pixels.
    UINT height;
    bool past_white; ///< The picture goes past white: the smoothed one is folded (fold.h, by what cmaa2_passes bound), and so is the mix.
    bool follows; ///< The last frame is of use...
    float rows[3][4]; ///< ...by these (wsmod_view_motion).
} WSModFrameMix;

/// Call when the game makes its device.
///
/// @param device    The device.
/// @param context1  The immediate context's ID3D11DeviceContext1, or nullptr.
void wsmod_last_frame_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1);

/// Call once a frame to mix it with the one that was mixed last. What the game has bound is put back.
///
/// @param context  The immediate context.
/// @param mix      With what.
/// @return The picture, which is kept for the next frame; nullptr if something could not be made (logged once).
[[nodiscard]] ID3D11ShaderResourceView* wsmod_last_frame_mix(ID3D11DeviceContext* context, const WSModFrameMix* mix);

#endif
