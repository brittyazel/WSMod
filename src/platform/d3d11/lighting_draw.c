// lighting_draw.c - see lighting_draw.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting_draw.h"

#include "textures.h"
#include "../com.h"

#include <math.h>

/// The texture's binding and samples tell.
ID3D11ShaderResourceView* wsmod_lighting_draw_depth(ID3D11DeviceContext* context, D3D11_TEXTURE2D_DESC* desc) {
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 3, 1, &depth);
    D3D11_TEXTURE2D_DESC read;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)depth, &read);
    const bool is_depth = texture && (read.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0 && read.SampleDesc.Count == 1;
    WSMOD_RELEASE(texture);
    if (!is_depth) {
        WSMOD_RELEASE(depth);
        return nullptr;
    }
    if (desc) {
        *desc = read;
    }
    return depth;
}

/// By the first viewport.
bool wsmod_lighting_draw_covers(ID3D11DeviceContext* context, const UINT width, const UINT height) {
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(context, &count, viewports);
    return count >= 1 && fabsf(viewports[0].TopLeftX) <= 1 && fabsf(viewports[0].TopLeftY) <= 1 &&
        fabsf(viewports[0].Width - (float)width) <= 1 && fabsf(viewports[0].Height - (float)height) <= 1;
}
