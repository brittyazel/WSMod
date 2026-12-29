// fullscreen.c - the triangle, states, and binds of a full-screen pass (see fullscreen.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "fullscreen.h"

#include "fullscreen_shaders.h"
#include "hooks.h"

#include "../com.h"

/// Makes the vertex shader and the two states; on a failure gives back what was made.
bool wsmod_d3d11_fullscreen_make(ID3D11Device* device, WSModD3D11Fullscreen* fullscreen) {
    const D3D11_RASTERIZER_DESC raster = {
            .FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE,
        };
    const D3D11_DEPTH_STENCIL_DESC no_depth = {
            .DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS,
        };
    const bool made = SUCCEEDED(wsmod_d3d11_create_vertex_shader(device, fullscreen_vs, sizeof fullscreen_vs,
            &fullscreen->vertex)) &&
        SUCCEEDED(ID3D11Device_CreateRasterizerState(device, &raster, &fullscreen->raster)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilState(device, &no_depth, &fullscreen->no_depth));
    if (!made) {
        wsmod_d3d11_fullscreen_release(fullscreen);
    }
    return made;
}

/// Releases each object and clears its pointer.
void wsmod_d3d11_fullscreen_release(WSModD3D11Fullscreen* fullscreen) {
    WSMOD_RELEASE_CLEAR(fullscreen->vertex);
    WSMOD_RELEASE_CLEAR(fullscreen->raster);
    WSMOD_RELEASE_CLEAR(fullscreen->no_depth);
}

/// The input assembler, the shader stages before the pixel shader, the rasterizer, and the depth-stencil state.
void wsmod_d3d11_fullscreen_bind(ID3D11DeviceContext* context, const WSModD3D11Fullscreen* fullscreen,
                                 const UINT width, const UINT height) {
    ID3D11DeviceContext_IASetInputLayout(context, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(context, fullscreen->vertex, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(context, nullptr, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(context, nullptr, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(context, nullptr, nullptr, 0);
    ID3D11DeviceContext_RSSetState(context, fullscreen->raster);
    wsmod_d3d11_fullscreen_size(context, width, height);
    ID3D11DeviceContext_OMSetDepthStencilState(context, fullscreen->no_depth, 0);
}

/// One viewport.
void wsmod_d3d11_fullscreen_size(ID3D11DeviceContext* context, const UINT width, const UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
    ID3D11DeviceContext_RSSetViewports(context, 1, &viewport);
}

/// Three vertices, through the game's Draw without the hook.
void wsmod_d3d11_fullscreen_draw(ID3D11DeviceContext* context) {
    wsmod_d3d11_draw(context, 3, 0);
}
