// land_drawing.c - see land_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_drawing.h"

#include "distance_render_shaders.h"
#include "far_sea.h"
#include "land_textures.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/predication.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static_assert(sizeof(WSModFarConstants) % 16 == 0, "a constant buffer is whole rows of four floats");
static_assert(sizeof(WSModPatches) % 16 == 0 && offsetof(WSModPatches, patches) % 16 == 0);

// The shaders' own registers, beside those of game/far_view: ones none of the game's shaders use, so nothing has to be
// put back there.
static constexpr UINT PATCHES_SLOT = 10;
static constexpr UINT SEA_DISTANCE_SLOT = 19;
static constexpr UINT GROUND_SLOT = 20;

/// A patch has so many corners in each direction, and two triangles for each of its steps.
#define PATCH_CORNERS (WSMOD_PATCH_STEPS + 1)
#define PATCH_INDICES (WSMOD_PATCH_STEPS * WSMOD_PATCH_STEPS * 6)

static ID3D11DeviceContext* g_context; ///< The game's immediate context, which it keeps for as long as it runs.
static ID3D11DeviceContext1* g_context1;
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11VertexShader* g_land_vertex;
static ID3D11PixelShader* g_land_pixel;
static ID3D11Buffer* g_constants;
static ID3D11Buffer* g_patches;
static ID3D11Buffer* g_corners; ///< Which corners a patch's triangles have.
static ID3D11SamplerState* g_samplers[2];
static ID3D11BlendState* g_no_light; ///< Writes none.
static ID3D11DepthStencilState* g_nearest; ///< Draws what is nearer, and writes its depth.
static ID3D11DepthStencilState* g_same; ///< Draws what has the depth that is there.
static ID3D11BlendState* g_blending; ///< Over what is there; the alpha is 1 where the land is whole.

// The land's depth, as large as the world's, and a view of the world's.
static ID3D11DepthStencilView* g_land_depth;
static ID3D11ShaderResourceView* g_land_depth_view;
static ID3D11ShaderResourceView* g_world_depth;
static UINT g_width;
static UINT g_height;
static bool g_failed; ///< They cannot be made for that size.

/// Makes a buffer of constants that is written anew each frame.
///
/// @param device  The device.
/// @param size    Its size in bytes.
/// @param buffer  Receives it.
/// @return What Direct3D returned.
static HRESULT make_buffer(ID3D11Device* device, const size_t size, ID3D11Buffer** buffer) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = (UINT)size, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
            .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
        };
    return ID3D11Device_CreateBuffer(device, &desc, nullptr, buffer);
}

/// Makes the buffer of a patch's triangles: for each step, from the north-west, the half with that corner and the
/// other.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_corners(ID3D11Device* device) {
    uint16_t indices[PATCH_INDICES];
    size_t at = 0;
    for (size_t row = 0; row < WSMOD_PATCH_STEPS; row++) {
        for (size_t column = 0; column < WSMOD_PATCH_STEPS; column++) {
            const uint16_t north_west = (uint16_t)(row * PATCH_CORNERS + column);
            const uint16_t south_west = (uint16_t)(north_west + PATCH_CORNERS);
            const uint16_t step[6] = {
                    north_west, (uint16_t)(north_west + 1), south_west,
                    (uint16_t)(north_west + 1), (uint16_t)(south_west + 1), south_west,
                };
            memcpy(&indices[at], step, sizeof step);
            at += 6;
        }
    }
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = sizeof indices, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = indices};
    return ID3D11Device_CreateBuffer(device, &desc, &data, &g_corners);
}

/// Makes the states.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_states(ID3D11Device* device) {
    D3D11_SAMPLER_DESC sampler = {
            .Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
            .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 4,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    HRESULT hr = ID3D11Device_CreateSamplerState(device, &sampler, &g_samplers[0]);
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateSamplerState(device, &sampler, &g_samplers[1]);
    }
    D3D11_DEPTH_STENCIL_DESC depth = {
            .DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS,
        };
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilState(device, &depth, &g_nearest);
    }
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_EQUAL;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilState(device, &depth, &g_same);
    }
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBlendState(device, &blend, &g_blending);
    }
    const D3D11_BLEND_DESC no_light = {};
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateBlendState(device, &no_light, &g_no_light);
    }
    return hr;
}

/// Shaders, buffers and states.
bool wsmod_land_drawing_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
    HRESULT hr = wsmod_d3d11_fullscreen_make(device, &g_fullscreen) ? S_OK : E_FAIL;
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(device, distance_render_land_vs, sizeof distance_render_land_vs,
                                              &g_land_vertex);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, distance_render_land_ps, sizeof distance_render_land_ps,
                                             &g_land_pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(WSModFarConstants), &g_constants);
    }
    if (SUCCEEDED(hr)) {
        hr = make_buffer(device, sizeof(WSModPatches), &g_patches);
    }
    if (SUCCEEDED(hr)) {
        hr = make_corners(device);
    }
    if (SUCCEEDED(hr)) {
        hr = make_states(device);
    }
    if (FAILED(hr)) {
        wsmod_log("distance_render: could not make what the far land is drawn with (0x%08lx): it stays the game's",
                  (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Makes a view a shader reads the world's depth through.
///
/// @param device   The device.
/// @param texture  The depth.
/// @param format   Its format.
/// @return What Direct3D returned, or a failure for a format that is not known.
static HRESULT view_depth(ID3D11Device* device, ID3D11Texture2D* texture, const DXGI_FORMAT format) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {
            .Format = wsmod_d3d11_depth_view_format(format), .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    if (desc.Format == DXGI_FORMAT_UNKNOWN) {
        return E_NOTIMPL;
    }
    return ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, &desc, &g_world_depth);
}

/// Makes the land's depth.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_depth(ID3D11Device* device) {
    WSMOD_RELEASE_CLEAR(g_land_depth);
    WSMOD_RELEASE_CLEAR(g_land_depth_view);
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = g_width, .Height = g_height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_DEPTH_STENCIL_VIEW_DESC drawn = {
            .Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC read = {
            .Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    ID3D11Texture2D* depth = nullptr;
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &depth);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource*)depth, &drawn, &g_land_depth);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)depth, &read, &g_land_depth_view);
    }
    WSMOD_RELEASE(depth);
    return hr;
}

/// Has the land's depth as large as the world's, and a view of its depth, unless they are there already.
///
/// @param depth    The world's depth.
/// @param desc     What it is like.
/// @return False if they cannot be made (logged once a size).
static bool fit_depths(ID3D11Texture2D* depth, const D3D11_TEXTURE2D_DESC* desc) {
    const bool fits = desc->Width == g_width && desc->Height == g_height;
    if (fits && (g_failed || wsmod_d3d11_view_is_of((ID3D11View*)g_world_depth, depth))) {
        return !g_failed;
    }
    WSMOD_RELEASE_CLEAR(g_world_depth);
    g_width = desc->Width;
    g_height = desc->Height;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(g_context, &device);
    HRESULT hr = view_depth(device, depth, desc->Format);
    if (SUCCEEDED(hr) && !fits) {
        hr = make_depth(device);
    }
    WSMOD_RELEASE(device);
    g_failed = FAILED(hr);
    if (g_failed) {
        wsmod_log("distance_render: could not make the far land's depth (%ux%u, 0x%08lx): there is none",
                  g_width, g_height, (unsigned long)hr);
    }
    return !g_failed;
}

/// Writes a buffer anew.
///
/// @param buffer   The buffer.
/// @param data     What to write.
/// @param size     How many bytes.
/// @return False if it cannot be written.
static bool write_buffer(ID3D11Buffer* buffer, const void* data, const size_t size) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(g_context, (ID3D11Resource*)buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    memcpy(mapped.pData, data, size);
    ID3D11DeviceContext_Unmap(g_context, (ID3D11Resource*)buffer, 0);
    return true;
}

/// Binds what the land's shaders read. Nothing else has those registers.
///
/// @param drawing  What the land is drawn with.
static void bind_inputs(const WSModLandDrawing* drawing) {
    ID3D11ShaderResourceView* const sea_distance = wsmod_far_sea_distance();
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_VSSetShaderResources(g_context, GROUND_SLOT, 1, &drawing->ground[WSMOD_GROUND_HEIGHTS]);
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_constants);
    ID3D11DeviceContext_PSSetSamplers(g_context, WSMOD_FAR_SAMPLERS_SLOT, 2, g_samplers);
    ID3D11DeviceContext_PSSetShaderResources(g_context, SEA_DISTANCE_SLOT, 1, &sea_distance);
    ID3D11DeviceContext_PSSetShaderResources(g_context, GROUND_SLOT, WSMOD_GROUND_TEXTURES, drawing->ground);
    ID3D11DeviceContext_PSSetShaderResources(g_context, WSMOD_FAR_DEPTH_SLOT, 1, &g_world_depth);
    ID3D11DeviceContext_PSSetShaderResources(g_context, WSMOD_FAR_SKY_SLOT, 1, &drawing->sky);
}

/// Draws the patches twice: their depth, with the sea over it, then what is nearest at each pixel over the light. Then
/// whatever else wants to be there.
///
/// @param drawing  What the land is drawn with.
static void draw_passes(const WSModLandDrawing* drawing) {
    ID3D11Buffer* game_indices = nullptr; // the pass state does not have them
    DXGI_FORMAT game_format = DXGI_FORMAT_UNKNOWN;
    UINT game_offset = 0;
    ID3D11DeviceContext_IAGetIndexBuffer(g_context, &game_indices, &game_format, &game_offset);
    constexpr FLOAT none[4] = {};
    const UINT count = (UINT)drawing->patch_count;
    // the targets first: the world's depth is one of the game's, and is read here
    wsmod_d3d11_set_targets(g_context, 0, nullptr, g_land_depth);
    ID3D11DeviceContext_ClearDepthStencilView(g_context, g_land_depth, D3D11_CLEAR_DEPTH, 1.0f, 0);
    bind_inputs(drawing);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, g_width, g_height); // but for its vertex shader
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_nearest, 0);
    wsmod_far_sea_put_in_land(); // first: the most of the bed is not drawn at all then
    ID3D11DeviceContext_PSSetShader(g_context, nullptr, nullptr, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, PATCHES_SLOT, 1, &g_patches);
    ID3D11DeviceContext_IASetIndexBuffer(g_context, g_corners, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_VSSetShader(g_context, g_land_vertex, nullptr, 0);
    wsmod_d3d11_draw_indexed_instanced(g_context, PATCH_INDICES, count);

    wsmod_d3d11_set_targets(g_context, 1, &drawing->light, g_land_depth);
    ID3D11DeviceContext_PSSetShader(g_context, g_land_pixel, nullptr, 0);
    ID3D11DeviceContext_OMSetBlendState(g_context, g_blending, none, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_same, 0);
    wsmod_d3d11_draw_indexed_instanced(g_context, PATCH_INDICES, count);

    const WSModFarView view = {
            .context = g_context, .scene = drawing->scene, .constants = &drawing->constants, .nearest = g_nearest,
            .same = g_same, .over = g_blending, .nothing = g_no_light,
        };
    wsmod_far_view_drawn(&view);

    // the world's depth and the sky's picture are drawn into again: a target cannot be bound as a texture too
    ID3D11ShaderResourceView* const nothing[2] = {};
    static_assert(WSMOD_FAR_SKY_SLOT - WSMOD_FAR_DEPTH_SLOT == 1);
    ID3D11DeviceContext_PSSetShaderResources(g_context, WSMOD_FAR_DEPTH_SLOT, 2, nothing);
    ID3D11DeviceContext_PSSetShaderResources(g_context, SEA_DISTANCE_SLOT, 1, nothing);
    wsmod_far_sea_unmark(g_land_depth_view);
    ID3D11DeviceContext_IASetIndexBuffer(g_context, game_indices, game_format, game_offset);
    WSMOD_RELEASE(game_indices);
}

/// Everything the passes need, then them, with the game's state put back after. A predicate of the game's would have
/// them skipped.
bool wsmod_land_draw(WSModLandDrawing* drawing) {
    D3D11_TEXTURE2D_DESC depth_desc;
    ID3D11Texture2D* depth = wsmod_d3d11_view_texture((ID3D11View*)drawing->depth, &depth_desc);
    const bool fits = depth && fit_depths(depth, &depth_desc);
    WSMOD_RELEASE(depth);
    if (!fits) {
        return false;
    }
    drawing->constants.screen[0] = 1.0f / (float)g_width;
    drawing->constants.screen[1] = 1.0f / (float)g_height;
    const size_t patches_size = offsetof(WSModPatches, patches) +
        drawing->patch_count * sizeof drawing->patches.patches[0];
    if (!write_buffer(g_constants, &drawing->constants, sizeof drawing->constants) ||
        !write_buffer(g_patches, &drawing->patches, patches_size)) {
        return false;
    }
    constexpr WSModD3D11PassSlots no_slots = {};
    WSModD3D11PassState saved;
    WSModD3D11Predication held;
    wsmod_d3d11_predication_lift(g_context, &held);
    wsmod_d3d11_pass_state_save(g_context, g_context1, &no_slots, &saved);
    draw_passes(drawing);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
    wsmod_d3d11_predication_restore(g_context, &held);
    return true;
}
