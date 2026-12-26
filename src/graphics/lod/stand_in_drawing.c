// stand_in_drawing.c - see stand_in_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_in_drawing.h"

#include "lod_shaders.h"
#include "model_pictures.h"
#include "stand_ins.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"

#include <string.h>

// lod.hlsl's registers
static constexpr UINT STAND_INS_SLOT = WSMOD_FAR_FREE_TEXTURES;
static constexpr UINT PICTURES_SLOT = WSMOD_FAR_FREE_TEXTURES + 1;

static ID3D11VertexShader* g_vertex;
static ID3D11PixelShader* g_pixel;
static ID3D11Buffer* g_drawn;
static ID3D11ShaderResourceView* g_drawn_view;
static ID3D11Buffer* g_corners; ///< Which corners a picture's two triangles have.

/// The shaders and the buffers.
bool wsmod_stand_in_drawing_init(ID3D11Device* device) {
    HRESULT hr = wsmod_d3d11_create_vertex_shader(device, lod_stand_in_vs, sizeof lod_stand_in_vs, &g_vertex);
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, lod_stand_in_ps, sizeof lod_stand_in_ps, &g_pixel);
    }
    const D3D11_BUFFER_DESC drawn = {
            .ByteWidth = WSMOD_MOST_STAND_INS * sizeof(WSModStandInDrawn), .Usage = D3D11_USAGE_DYNAMIC,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBuffer(device, &drawn, nullptr, &g_drawn);
    }
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {.NumElements = WSMOD_MOST_STAND_INS * WSMOD_STAND_IN_ROWS},
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)g_drawn, &view, &g_drawn_view);
    }
    constexpr uint16_t corners[] = {0, 1, 2, 1, 3, 2};
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = sizeof corners, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = corners};
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBuffer(device, &desc, &data, &g_corners);
    }
    if (FAILED(hr)) {
        wsmod_log("lod: could not make what the stand-ins are drawn with (0x%08lx): there are none", (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Writes them, then draws them over the land.
void wsmod_stand_in_draw(const WSModFarView* view, const WSModStandInDrawn* drawn, const size_t count) {
    ID3D11DeviceContext* context = view->context;
    ID3D11ShaderResourceView* const pictures = wsmod_model_pictures_view();
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)g_drawn, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    memcpy(mapped.pData, drawn, count * sizeof *drawn);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)g_drawn, 0);
    ID3D11DeviceContext_VSSetShaderResources(context, STAND_INS_SLOT, 1, &g_drawn_view);
    ID3D11DeviceContext_PSSetShaderResources(context, PICTURES_SLOT, 1, &pictures);
    ID3D11DeviceContext_IASetIndexBuffer(context, g_corners, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_VSSetShader(context, g_vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, g_pixel, nullptr, 0);
    ID3D11DeviceContext_OMSetDepthStencilState(context, view->nearest, 0);
    wsmod_d3d11_draw_indexed_instanced(context, 6, (UINT)count);
}
