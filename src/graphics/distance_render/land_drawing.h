// land_drawing - the passes that draw the far land
//
// Over the finished light of the world: the land's depth alone, then the land, each pixel once, where nothing solid is
// and where the detailed world's ground fades, then whatever else wants to be there (game/far_view;
// distance_render.hlsl). Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_DRAWING_H
#define WSMOD_DISTANCE_RENDER_LAND_DRAWING_H

#include "land_patches.h"

#include "../../platform/game/far_view.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// What the land is drawn with.
typedef struct {
    const uint8_t* scene; ///< The scene it is drawn for.
    WSModFarConstants constants; ///< But for the size of the screen, which wsmod_land_draw fills in.
    WSModPatches patches;
    size_t patch_count; ///< Can be 0 when there is far sea.
    ID3D11ShaderResourceView* const* ground; ///< WSMOD_GROUND_TEXTURES views (land_textures).
    ID3D11ShaderResourceView* sky; ///< The blurred picture of the sky the haze takes its color from.
    ID3D11ShaderResourceView* clouds; ///< The sky all around; nullptr: there are no clouds.
    ID3D11RenderTargetView* light; ///< The world's light, which it is drawn over.
    ID3D11DepthStencilView* depth; ///< The world's depth.
} WSModLandDrawing;

/// Call once, when the game has made its device: makes the shaders and what they need.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
/// @return False if something cannot be made (logged).
[[nodiscard]] bool wsmod_land_drawing_init(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call to draw the land.
///
/// @param drawing  With what; some of its constants are filled in.
/// @return False if a depth as large as the world's cannot be made (logged once a size).
[[nodiscard]] bool wsmod_land_draw(WSModLandDrawing* drawing);

#endif
