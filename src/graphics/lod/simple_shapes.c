// simple_shapes.c - see simple_shapes.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "simple_shapes.h"

#include "../../platform/com.h"
#include "../../platform/log.h"

static ID3D11DeviceContext* g_context;
static ID3D11Buffer* g_shapes;
static ID3D11ShaderResourceView* g_view;

/// The buffer and its view.
bool wsmod_simple_shapes_make(ID3D11DeviceContext* context) {
    g_context = context;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(context, &device);
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = WSMOD_SIMPLE_SHAPES * sizeof(WSModSimpleShape), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, nullptr, &g_shapes);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {.NumElements = desc.ByteWidth / (4 * sizeof(float))},
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)g_shapes, &view, &g_view);
    }
    WSMOD_RELEASE(device);
    if (FAILED(hr)) {
        wsmod_log("lod: could not make room for simple shapes (0x%08lx): there are no stand-ins", (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// At their places in the buffer.
void wsmod_simple_shapes_put(const size_t first, const WSModSimpleShape* shapes, const size_t count) {
    const D3D11_BOX place = {
            .left = (UINT)(first * sizeof *shapes), .right = (UINT)((first + count) * sizeof *shapes), .bottom = 1,
            .back = 1,
        };
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_shapes, 0, &place, shapes, 0, 0);
}

/// Of all of them.
ID3D11ShaderResourceView* wsmod_simple_shapes_view() {
    return g_view;
}
