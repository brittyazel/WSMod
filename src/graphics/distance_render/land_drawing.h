// land_drawing - the passes that draw the far land
//
// Three, one after the other, over the finished light of the world: the depth of the detailed world where that does not
// fade; the land against it, into a picture of its own; and that picture over the light, where nothing else is and
// where the detailed world's ground fades (distance_render.hlsl). Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_DRAWING_H
#define WSMOD_DISTANCE_RENDER_LAND_DRAWING_H

#include "land_patches.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// distance_render.hlsl's cbuffer Land.
typedef struct {
    float sky[9][4];
    float sun[4];
    float to_sun[4];
    float light_axes[3][4];
    float middle[4];
    float haze[4];
    float to_picture[4];
    float to_clip[4][4];
    float eye[4];
    float axes[3][4];
    float view[4];
    float screen[4]; ///< The first two are filled in by wsmod_land_draw.
} WSModLandConstants;

/// What the land is drawn with.
typedef struct {
    WSModLandConstants constants;
    WSModPatches patches;
    size_t patch_count; ///< At least 1.
    ID3D11ShaderResourceView* const* ground; ///< WSMOD_GROUND_TEXTURES views (land_textures).
    ID3D11ShaderResourceView* sky; ///< The blurred picture of the sky the haze takes its colour from.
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
/// @return False if a picture as large as the world's cannot be made (logged once a size).
[[nodiscard]] bool wsmod_land_draw(WSModLandDrawing* drawing);

#endif
