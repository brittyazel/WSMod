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
    ID3D11PixelShader* depth; ///< Only leaves out where there is nothing.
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
        hr = wsmod_d3d11_create_pixel_shader(device, lod_stand_in_depth_ps, sizeof lod_stand_in_depth_ps,
                                             &g_pictures.depth);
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
        hr = wsmod_d3d11_create_pixel_shader(device, lod_simple_depth_ps, sizeof lod_simple_depth_ps,
                                             &g_simple.depth);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffers(device, WSMOD_MOST_SHAPES, sizeof(WSModSimpleDrawn), in_order, SIMPLE_INDICES, &g_simple);
    }
    if (FAILED(hr)) {
        wsmod_log("lod: could not make what the stand-ins are drawn with (0x%08lx): there are none", (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Writes which of a form are drawn next.
///
/// @param context  The game's immediate context.
/// @param form     The form.
/// @param drawn    They.
/// @param size     How many bytes one of them has.
/// @param count    How many there are; can be 0.
/// @return How many can be drawn: none if they could not be written.
static UINT put(ID3D11DeviceContext* context, const Form* form, const void* drawn, const size_t size,
                const size_t count) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (count == 0 || FAILED(ID3D11DeviceContext_Map(context, (ID3D11Resource*)form->drawn, 0,
                                                     D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return 0;
    }
    memcpy(mapped.pData, drawn, count * size);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource*)form->drawn, 0);
    return (UINT)count;
}

/// Draws those of a form that were written last.
///
/// @param context  The game's immediate context.
/// @param form     The form.
/// @param pixel    With which of its pixel shaders.
/// @param count    How many there are; can be 0.
static void draw_form(ID3D11DeviceContext* context, const Form* form, ID3D11PixelShader* pixel, const UINT count) {
    if (count == 0) {
        return;
    }
    ID3D11ShaderResourceView* const shapes = wsmod_simple_shapes_view();
    ID3D11ShaderResourceView* const* kinds = form == &g_simple ? &shapes : wsmod_model_pictures_views();
    const UINT views = form == &g_simple ? 1 : WSMOD_PICTURE_ARRAYS;
    ID3D11DeviceContext_VSSetShaderResources(context, DRAWN_SLOT, 1, &form->drawn_view);
    ID3D11DeviceContext_VSSetShaderResources(context, KINDS_SLOT, views, kinds);
    ID3D11DeviceContext_PSSetShaderResources(context, KINDS_SLOT, views, kinds);
    ID3D11DeviceContext_IASetIndexBuffer(context, form->indices, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_VSSetShader(context, form->vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, pixel, nullptr, 0);
    wsmod_d3d11_draw_indexed_instanced(context, form->index_count, count);
}

/// The whole ones first, the simple shapes before the pictures: they hide more. Then those that come up or go: their
/// depths, and then at each pixel only the nearest. One over the other as they come, the parts of a tower showed
/// through each other.
void wsmod_stand_in_draw(const WSModFarView* view, const WSModStandInsDrawn* drawn) {
    constexpr FLOAT none[4] = {};
    ID3D11DeviceContext* context = view->context;
    ID3D11DeviceContext_OMSetDepthStencilState(context, view->nearest, 0);
    draw_form(context, &g_simple, g_simple.pixel,
              put(context, &g_simple, drawn->simple, sizeof drawn->simple[0], drawn->simple_count));
    draw_form(context, &g_pictures, g_pictures.pixel,
              put(context, &g_pictures, drawn->pictures, sizeof drawn->pictures[0], drawn->picture_count));

    const UINT simple = put(context, &g_simple, &drawn->simple[WSMOD_MOST_SHAPES - drawn->fading_simple],
                            sizeof drawn->simple[0], drawn->fading_simple);
    const UINT pictures = put(context, &g_pictures, &drawn->pictures[WSMOD_MOST_PICTURES - drawn->fading_pictures],
                              sizeof drawn->pictures[0], drawn->fading_pictures);
    if (simple + pictures == 0) {
        return;
    }
    ID3D11DeviceContext_OMSetBlendState(context, view->nothing, none, 0xffffffff);
    draw_form(context, &g_simple, g_simple.depth, simple);
    draw_form(context, &g_pictures, g_pictures.depth, pictures);
    ID3D11DeviceContext_OMSetBlendState(context, view->over, none, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(context, view->same, 0);
    draw_form(context, &g_simple, g_simple.pixel, simple);
    draw_form(context, &g_pictures, g_pictures.pixel, pictures);
}
