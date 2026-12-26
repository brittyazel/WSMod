// model_pictures.c - see model_pictures.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_pictures.h"

#include "model_pictures_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/predication.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdlib.h>

/// model_pictures.hlsl's cbuffer Picture.
typedef struct {
    float toward[4];
    float reach[4];
    float holes[4];
    float part[4];
} PictureConstants;

// The shaders' registers, as game/far_view's: ones none of the game's shaders use.
static constexpr UINT CONSTANTS_SLOT = 11;
static constexpr UINT SAMPLER_SLOT = 14;
static constexpr UINT POINTS_SLOT = 20;
static constexpr UINT LAYERS_SLOT = 21;

/// A picture is drawn 2 ^ SMALLER times as large, and its smaller sizes are kept: SIZES of them. Of a small one those
/// but the first.
static constexpr UINT SMALLER = 2;
static constexpr UINT SIZES = 5;
static_assert(WSMOD_SMALL_WIDTH * 2 == WSMOD_PICTURE_WIDTH && WSMOD_SMALL_HEIGHT * 2 == WSMOD_PICTURE_HEIGHT);
static constexpr UINT DRAWN_WIDTH = WSMOD_PICTURE_WIDTH << SMALLER;
static constexpr UINT DRAWN_HEIGHT = WSMOD_PICTURE_HEIGHT << SMALLER;

static ID3D11DeviceContext* g_context;
static ID3D11DeviceContext1* g_context1;
static ID3D11Device* g_device;
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11VertexShader* g_vertex;
static ID3D11PixelShader* g_pixel;
static ID3D11Buffer* g_constants;
static ID3D11SamplerState* g_sampler;
static ID3D11DepthStencilState* g_nearest;
// the ordinary ones, then the small ones
static ID3D11Texture2D* g_pictures[WSMOD_PICTURE_ARRAYS];
static ID3D11ShaderResourceView* g_pictures_views[WSMOD_PICTURE_ARRAYS];
// a picture while it is drawn
static ID3D11Texture2D* g_drawn;
static ID3D11RenderTargetView* g_drawn_target;
static ID3D11ShaderResourceView* g_drawn_view;
static ID3D11DepthStencilView* g_drawn_depth;

/// Its shape and textures.
void wsmod_model_kind_free(WSModModelKind* kind) {
    if (!kind) {
        return;
    }
    wsmod_model_shape_free(&kind->shape);
    free(kind->simple);
    for (size_t i = 0; i < WSMOD_MODEL_PARTS * WSMOD_MODEL_LAYERS; i++) {
        free(kind->textures[i / WSMOD_MODEL_LAYERS][i % WSMOD_MODEL_LAYERS]);
    }
    free(kind);
}

/// Makes an array of pictures.
///
/// @param array  Which.
/// @return What Direct3D returned.
static HRESULT make_pictures(const UINT array) {
    static_assert(WSMOD_PICTURES * WSMOD_PICTURE_SIDES <= D3D11_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION);
    static_assert(WSMOD_SMALL_KINDS * WSMOD_PICTURE_SIDES <= D3D11_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION);
    const UINT kinds = array == 0 ? WSMOD_PICTURES : WSMOD_SMALL_KINDS;
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_PICTURE_WIDTH >> array, .Height = WSMOD_PICTURE_HEIGHT >> array,
            .MipLevels = SIZES - array, .ArraySize = kinds * WSMOD_PICTURE_SIDES, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    HRESULT hr = wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_pictures[array]);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_pictures[array], nullptr,
                                                   &g_pictures_views[array]);
    }
    return hr;
}

/// Makes what a picture is drawn into.
///
/// @return What Direct3D returned.
static HRESULT make_drawn() {
    D3D11_TEXTURE2D_DESC desc = {
            .Width = DRAWN_WIDTH, .Height = DRAWN_HEIGHT, .MipLevels = SMALLER + SIZES, .ArraySize = 1,
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
            .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS,
        };
    HRESULT hr = wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_drawn);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_drawn, nullptr, &g_drawn_target);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_drawn, nullptr, &g_drawn_view);
    }
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.MiscFlags = 0;
    ID3D11Texture2D* depth = nullptr;
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &depth);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilView(g_device, (ID3D11Resource*)depth, nullptr, &g_drawn_depth);
    }
    WSMOD_RELEASE(depth);
    return hr;
}

/// Makes the shaders, the buffer of constants and the states.
///
/// @return What Direct3D returned.
static HRESULT make_objects() {
    HRESULT hr = wsmod_d3d11_fullscreen_make(g_device, &g_fullscreen) ? S_OK : E_FAIL;
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(g_device, lod_picture_vs, sizeof lod_picture_vs,
                                              &g_vertex);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(g_device, lod_picture_ps, sizeof lod_picture_ps,
                                             &g_pixel);
    }
    const D3D11_BUFFER_DESC constants = {
            .ByteWidth = sizeof(PictureConstants), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBuffer(g_device, &constants, nullptr, &g_constants);
    }
    const D3D11_SAMPLER_DESC sampler = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
            .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateSamplerState(g_device, &sampler, &g_sampler);
    }
    const D3D11_DEPTH_STENCIL_DESC depth = {
            .DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilState(g_device, &depth, &g_nearest);
    }
    return hr;
}

/// The objects, then the textures.
bool wsmod_model_pictures_make(ID3D11DeviceContext* context) {
    g_context = context;
    g_context1 = wsmod_d3d11_context1(context);
    ID3D11DeviceContext_GetDevice(context, &g_device);
    HRESULT hr = make_objects();
    for (UINT array = 0; array < WSMOD_PICTURE_ARRAYS && SUCCEEDED(hr); array++) {
        hr = make_pictures(array);
    }
    if (SUCCEEDED(hr)) {
        hr = make_drawn();
    }
    if (FAILED(hr)) {
        wsmod_log("lod: could not make what the pictures of models are drawn with (0x%08lx): there are none",
                  (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Makes a texture that has the pixels of one of a kind's.
///
/// @param pixels  Them.
/// @param view    Receives a view of it.
/// @return What Direct3D returned.
static HRESULT make_texture(const uint8_t* pixels, ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_MODEL_TEXTURE_SIDE, .Height = WSMOD_MODEL_TEXTURE_SIDE, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = pixels, .SysMemPitch = WSMOD_MODEL_TEXTURE_SIDE * 4};
    ID3D11Texture2D* texture = nullptr;
    HRESULT hr = wsmod_d3d11_create_texture_2d(g_device, &desc, &data, &texture);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)texture, nullptr, view);
    }
    WSMOD_RELEASE(texture);
    return hr;
}

/// Makes a buffer that has some data and is never changed.
///
/// @param data    The data.
/// @param size    Its size in bytes.
/// @param bind    What it is for.
/// @param buffer  Receives it.
/// @return What Direct3D returned.
static HRESULT make_buffer(const void* data, const size_t size, const UINT bind, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = (UINT)size, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    return ID3D11Device_CreateBuffer(g_device, &desc, &initial, buffer);
}

/// What a kind's pictures are drawn from, on the graphics card.
typedef struct {
    ID3D11Buffer* points;
    ID3D11ShaderResourceView* points_view;
    ID3D11Buffer* indices;
    ID3D11ShaderResourceView* layers[WSMOD_MODEL_PARTS][WSMOD_MODEL_LAYERS];
} KindObjects;

/// Makes it.
///
/// @param kind  The kind.
/// @param out   Receives it, also in part.
/// @return What Direct3D returned.
static HRESULT make_kind(const WSModModelKind* kind, KindObjects* out) {
    const WSModModelShape* shape = &kind->shape;
    HRESULT hr = make_buffer(shape->points, shape->point_count * sizeof *shape->points, D3D11_BIND_SHADER_RESOURCE,
                             &out->points);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {.NumElements = shape->point_count * WSMOD_MODEL_POINT_ROWS},
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)out->points, &view, &out->points_view);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(shape->indices, shape->index_count * sizeof *shape->indices, D3D11_BIND_INDEX_BUFFER,
                         &out->indices);
    }
    for (size_t part = 0; part < shape->part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS && SUCCEEDED(hr); i++) {
            if (kind->textures[part][i]) {
                hr = make_texture(kind->textures[part][i], &out->layers[part][i]);
            }
        }
    }
    return hr;
}

/// Gives it back.
///
/// @param objects  It.
static void release_kind(KindObjects* objects) {
    WSMOD_RELEASE(objects->points_view);
    WSMOD_RELEASE(objects->points);
    WSMOD_RELEASE(objects->indices);
    for (size_t i = 0; i < WSMOD_MODEL_PARTS * WSMOD_MODEL_LAYERS; i++) {
        WSMOD_RELEASE(objects->layers[i / WSMOD_MODEL_LAYERS][i % WSMOD_MODEL_LAYERS]);
    }
}

/// Which part of a kind's picture is drawn.
typedef struct {
    size_t place; ///< Where it goes among the pictures.
    size_t across; ///< How many parts there are each way.
    size_t column; ///< From the left.
    size_t row; ///< From above.
} Part;

/// Draws a kind from one side, and puts that into the array.
///
/// @param part     Which part of it.
/// @param side     The side's number.
/// @param shape    Its shape.
/// @param objects  What it is drawn from.
static void draw_side(const Part* part, const size_t side, const WSModModelShape* shape,
                      const KindObjects* objects) {
    constexpr FLOAT nothing[4] = {};
    constexpr float circle = 6.2831853f;
    const float angle = circle * (float)side / WSMOD_PICTURE_SIDES;
    ID3D11DeviceContext_ClearRenderTargetView(g_context, g_drawn_target, nothing);
    ID3D11DeviceContext_ClearDepthStencilView(g_context, g_drawn_depth, D3D11_CLEAR_DEPTH, 1.0f, 0);
    for (size_t k = 0; k < shape->part_count; k++) {
        PictureConstants constants = {
                .toward = {cosf(angle), 0.0f, sinf(angle)},
                .reach = {shape->low, shape->high - shape->low, shape->wide},
                .part = {(float)part->across, (float)part->across - 1.0f - 2.0f * (float)part->column,
                         2.0f * (float)part->row - (float)part->across + 1.0f},
            };
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
            constants.holes[i] = shape->parts[k].layers[i].holes ? 1.0f : 0.0f;
        }
        ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_constants, 0, nullptr, &constants, 0, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_context, LAYERS_SLOT, WSMOD_MODEL_LAYERS, objects->layers[k]);
        ID3D11DeviceContext_IASetIndexBuffer(g_context, objects->indices, DXGI_FORMAT_R16_UINT,
                                             shape->parts[k].first * (UINT)sizeof *shape->indices);
        wsmod_d3d11_draw_indexed_instanced(g_context, shape->parts[k].count, 1);
    }
    ID3D11DeviceContext_GenerateMips(g_context, g_drawn_view);
    const UINT array = part->place < WSMOD_PICTURES ? 0 : 1;
    const size_t place = array == 0 ? part->place : part->place - WSMOD_PICTURES;
    const UINT sizes = SIZES - array;
    for (UINT size = 0; size < sizes; size++) {
        const UINT to = (UINT)(place * WSMOD_PICTURE_SIDES + side) * sizes + size;
        ID3D11DeviceContext_CopySubresourceRegion(g_context, (ID3D11Resource*)g_pictures[array], to, 0, 0, 0,
                                                  (ID3D11Resource*)g_drawn, SMALLER + array + size, nullptr);
    }
}

/// Draws a kind from all sides.
///
/// @param first    Where it goes among the pictures.
/// @param across   How many parts it has each way.
/// @param shape    Its shape.
/// @param objects  What it is drawn from.
static void draw_sides(const size_t first, const size_t across, const WSModModelShape* shape,
                       const KindObjects* objects) {
    ID3D11Buffer* game_indices = nullptr; // the pass state does not have them
    DXGI_FORMAT game_format = DXGI_FORMAT_UNKNOWN;
    UINT game_offset = 0;
    ID3D11DeviceContext_IAGetIndexBuffer(g_context, &game_indices, &game_format, &game_offset);
    wsmod_d3d11_set_targets(g_context, 1, &g_drawn_target, g_drawn_depth);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, DRAWN_WIDTH, DRAWN_HEIGHT); // but for its vertex shader
    ID3D11DeviceContext_VSSetShader(g_context, g_vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(g_context, g_pixel, nullptr, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_VSSetShaderResources(g_context, POINTS_SLOT, 1, &objects->points_view);
    ID3D11DeviceContext_PSSetSamplers(g_context, SAMPLER_SLOT, 1, &g_sampler);
    ID3D11DeviceContext_OMSetBlendState(g_context, nullptr, nullptr, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_nearest, 0);
    for (size_t side = 0; side < WSMOD_PICTURE_SIDES; side++) {
        for (size_t i = 0; i < across * across; i++) {
            const Part part = {.place = first + i, .across = across, .column = i % across, .row = i / across};
            draw_side(&part, side, shape, objects);
        }
    }
    ID3D11ShaderResourceView* const nothing[WSMOD_MODEL_LAYERS] = {};
    ID3D11DeviceContext_VSSetShaderResources(g_context, POINTS_SLOT, 1, nothing);
    ID3D11DeviceContext_PSSetShaderResources(g_context, LAYERS_SLOT, WSMOD_MODEL_LAYERS, nothing);
    ID3D11DeviceContext_IASetIndexBuffer(g_context, game_indices, game_format, game_offset);
    WSMOD_RELEASE(game_indices);
}

/// What it is drawn from, then the pictures, with the game's state put back after. A predicate of the game's would have
/// them skipped.
bool wsmod_model_pictures_draw(const size_t first, const size_t across, const WSModModelKind* kind) {
    KindObjects objects = {};
    const bool made = SUCCEEDED(make_kind(kind, &objects));
    if (made) {
        constexpr WSModD3D11PassSlots no_slots = {};
        WSModD3D11PassState saved;
        WSModD3D11Predication held;
        wsmod_d3d11_predication_lift(g_context, &held);
        wsmod_d3d11_pass_state_save(g_context, g_context1, &no_slots, &saved);
        draw_sides(first, across, &kind->shape, &objects);
        wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
        wsmod_d3d11_predication_restore(g_context, &held);
    }
    release_kind(&objects);
    return made;
}

/// Of all of them.
ID3D11ShaderResourceView* const* wsmod_model_pictures_views() {
    return g_pictures_views;
}
