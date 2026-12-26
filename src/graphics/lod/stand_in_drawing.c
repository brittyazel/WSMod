// stand_in_drawing.c - see stand_in_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_in_drawing.h"

#include "lod_shaders.h"
#include "model_pictures.h"
#include "simple_shapes.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"

#include <string.h>

// lod.hlsl's registers
static constexpr UINT DRAWN_SLOT = WSMOD_FAR_FREE_TEXTURES;
static constexpr UINT KINDS_SLOT = WSMOD_FAR_FREE_TEXTURES + 1;

/// How many corners a picture has, and a simple shape.
#define PICTURE_INDICES 6
#define SIMPLE_INDICES (WSMOD_SIMPLE_TRIANGLES * 3)

/// What one of the two forms is drawn with.
typedef struct {
    ID3D11VertexShader* vertex;
    ID3D11PixelShader* pixel;
    ID3D11Buffer* drawn; ///< Those that are drawn, written anew each frame.
    ID3D11ShaderResourceView* drawn_view;
    ID3D11Buffer* indices; ///< Of one.
    UINT index_count;
} Form;

static Form g_pictures;
static Form g_simple;

/// Makes a form's buffers.
///
/// @param device   The device.
/// @param most     How many are drawn at most.
/// @param size     How many bytes one of them has.
/// @param indices  Which corners one has.
/// @param count    How many.
/// @param form     Receives them.
/// @return What Direct3D returned.
static HRESULT make_buffers(ID3D11Device* device, const size_t most, const size_t size, const uint16_t* indices,
                            const UINT count, Form* form) {
    const D3D11_BUFFER_DESC drawn = {
            .ByteWidth = (UINT)(most * size), .Usage = D3D11_USAGE_DYNAMIC,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    HRESULT hr = ID3D11Device_CreateBuffer(device, &drawn, nullptr, &form->drawn);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {.NumElements = drawn.ByteWidth / (4 * sizeof(float))},
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)form->drawn, &view, &form->drawn_view);
    }
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = count * (UINT)sizeof *indices, .Usage = D3D11_USAGE_IMMUTABLE,
            .BindFlags = D3D11_BIND_INDEX_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = indices};
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBuffer(device, &desc, &data, &form->indices);
    }
    form->index_count = count;
    return hr;
}

/// The shaders and the buffers of both forms.
bool wsmod_stand_in_drawing_init(ID3D11Device* device) {
    constexpr uint16_t corners[PICTURE_INDICES] = {0, 1, 2, 1, 3, 2};
    uint16_t in_order[SIMPLE_INDICES];
    for (size_t i = 0; i < SIMPLE_INDICES; i++) {
        in_order[i] = (uint16_t)i;
    }
    HRESULT hr = wsmod_d3d11_create_vertex_shader(device, lod_stand_in_vs, sizeof lod_stand_in_vs, &g_pictures.vertex);
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, lod_stand_in_ps, sizeof lod_stand_in_ps, &g_pictures.pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffers(device, WSMOD_MOST_PICTURES, sizeof(WSModStandInDrawn), corners, PICTURE_INDICES,
                          &g_pictures);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(device, lod_simple_vs, sizeof lod_simple_vs, &g_simple.vertex);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, lod_simple_ps, sizeof lod_simple_ps, &g_simple.pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffers(device, WSMOD_MOST_SHAPES, sizeof(WSModSimpleDrawn), in_order, SIMPLE_INDICES, &g_simple);
    }
    if (FAILED(hr)) {
        wsmod_log("lod: could not make what the stand-ins are drawn with (0x%08lx): there are none", (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Draws all of a form.
///
/// @param view   What they are drawn on.
/// @param form   The form.
/// @param drawn  Those that are drawn.
/// @param size   How many bytes one of them has.
/// @param count  How many there are; can be 0.
/// @param kinds  What each kind of them looks like.
/// @param views  How many views that is.
static void draw_form(const WSModFarView* view, const Form* form, const void* drawn, const size_t size,
                      const size_t count, ID3D11ShaderResourceView* const* kinds, const UINT views) {
    ID3D11DeviceContext* context = view->context;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (count == 0 || FAILED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)form->drawn, 0,
                                                     D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    memcpy(mapped.pData, drawn, count * size);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)form->drawn, 0);
    ID3D11DeviceContext_VSSetShaderResources(context, DRAWN_SLOT, 1, &form->drawn_view);
    ID3D11DeviceContext_VSSetShaderResources(context, KINDS_SLOT, views, kinds);
    ID3D11DeviceContext_PSSetShaderResources(context, KINDS_SLOT, views, kinds);
    ID3D11DeviceContext_IASetIndexBuffer(context, form->indices, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_VSSetShader(context, form->vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, form->pixel, nullptr, 0);
    wsmod_d3d11_draw_indexed_instanced(context, form->index_count, (UINT)count);
}

/// The simple shapes first: they hide more.
void wsmod_stand_in_draw(const WSModFarView* view, const WSModStandInsDrawn* drawn) {
    ID3D11DeviceContext_OMSetDepthStencilState(view->context, view->nearest, 0);
    ID3D11ShaderResourceView* const shapes = wsmod_simple_shapes_view();
    draw_form(view, &g_simple, drawn->simple, sizeof drawn->simple[0], drawn->simple_count, &shapes, 1);
    draw_form(view, &g_pictures, drawn->pictures, sizeof drawn->pictures[0], drawn->picture_count,
              wsmod_model_pictures_views(), WSMOD_PICTURE_ARRAYS);
}
