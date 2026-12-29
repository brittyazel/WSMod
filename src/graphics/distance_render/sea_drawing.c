// sea_drawing.c - see sea_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sea_drawing.h"

#include "sea_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/predication.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// The registers of sea.hlsl. None of the game's shaders use them.
static constexpr UINT SEA_SLOT = 10;
static constexpr UINT CELLS_SLOT = 17;
/// Where OceanPS has the two pictures of how much of each kind of wave there is, one after the other, and their tint.
static constexpr UINT MIX_SLOT = 8;
static constexpr UINT TINT_SLOT = 15;
/// The game marks the water's pixels in the stencil by the first of these. The second is ours, beside it: three bits
/// that say what kind of solid thing is there, by which the lamps go. No bit is free, but of these the game sets one at
/// most: the ground has 0x08, a model 0x10, 0x20, or none, and each takes the others away. Water over one keeps it.
static constexpr UINT8 WATER_MARK = 0x04;
static constexpr UINT8 FAR_MARK = 0x08 | 0x10 | 0x20;
static constexpr UINT8 BOTH_MARKS = WATER_MARK | FAR_MARK;

/// sea.hlsl's cbuffer Sea.
typedef struct {
    float first_cell[4];
    float shares_place[4];
} SeaConstants;

static ID3D11DeviceContext* g_context; ///< The game's immediate context; nullptr: nothing can be drawn.
static ID3D11DeviceContext1* g_context1;
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11PixelShader* g_distance_pixel;
static ID3D11PixelShader* g_land_pixel;
static ID3D11PixelShader* g_hidden_pixel;
static ID3D11VertexShader* g_surface_vertex;
static ID3D11Buffer* g_camera_buffer; ///< far_view.hlsl's cbuffer Far, of which only the camera is filled in.
static ID3D11Buffer* g_sea_buffer;
static ID3D11Texture2D* g_cells;
static ID3D11ShaderResourceView* g_cells_view;
static ID3D11DepthStencilState* g_mark; ///< Marks what the game has not, where nothing of the world is nearer.
static ID3D11DepthStencilState* g_unmark; ///< Takes our marks away.
static ID3D11DepthStencilState* g_marked; ///< Draws only where our marks are, and writes the depth.

static ID3D11Texture2D* g_shares; ///< How much of each kind of wave there is, cell by cell (WSModSeaShares).
static ID3D11ShaderResourceView* g_shares_view;
static ID3D11ShaderResourceView* g_no_waves;
static ID3D11ShaderResourceView* g_no_change;
static ID3D11ShaderResourceView* g_no_tint;
static ID3D11SamplerState* g_smooth;

static ID3D11ShaderResourceView* g_distance; ///< The game's picture of how far away the sea is.
static ID3D11DepthStencilView* g_marks; ///< The world's depth, as the game binds it to mark the water.

/// What the game's step has bound, and how large it is.
typedef struct {
    ID3D11RenderTargetView* water; ///< How much of it there is behind its surface.
    ID3D11RenderTargetView* surface; ///< How far away that is.
    UINT width;
    UINT height;
} Targets;

/// Finds what is bound to put the sea's distance into and to mark it.
///
/// @param targets  Receives the targets, with references.
/// @return False if they are not what is expected there.
static bool take_targets(Targets* targets) {
    ID3D11RenderTargetView* bound[2] = {};
    WSMOD_RELEASE_CLEAR(g_marks);
    ID3D11DeviceContext_OMGetRenderTargets(g_context, 2, bound, &g_marks);
    targets->water = bound[0];
    targets->surface = bound[1];
    D3D11_TEXTURE2D_DESC desc = {};
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)bound[1], &desc);
    targets->width = desc.Width;
    targets->height = desc.Height;
    bool there = texture && bound[0] && g_marks && desc.BindFlags & D3D11_BIND_SHADER_RESOURCE;
    if (there && !wsmod_d3d11_view_is_of((ID3D11View*)g_distance, texture)) {
        WSMOD_RELEASE_CLEAR(g_distance);
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext_GetDevice(g_context, &device);
        there = SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, nullptr,
                                                                &g_distance));
        WSMOD_RELEASE(device);
    }
    WSMOD_RELEASE(texture);
    return there;
}

/// Binds what sea.hlsl's pixel shaders read.
static void bind_sea() {
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, SEA_SLOT, 1, &g_sea_buffer);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 1, &g_cells_view);
}

/// Puts the sea into the game's pictures and marks it, as the game has just done with its own.
///
/// @param targets  The pictures.
static void put_distance(const Targets* targets) {
    // one of the pictures can still be bound to be read from the last frame, which making it a target ends
    constexpr WSModD3D11PassSlots slots = {.textures = {.first = 0, .count = WSMOD_D3D11_PASS_SLOTS}};
    WSModD3D11PassState saved;
    WSModD3D11Predication held;
    wsmod_d3d11_predication_lift(g_context, &held);
    wsmod_d3d11_pass_state_save(g_context, g_context1, &slots, &saved);
    ID3D11RenderTargetView* const both[2] = {targets->water, targets->surface};
    constexpr FLOAT none[4] = {};
    wsmod_d3d11_set_targets(g_context, 2, both, g_marks);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, targets->width, targets->height);
    ID3D11DeviceContext_OMSetBlendState(g_context, nullptr, none, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_mark, BOTH_MARKS);
    ID3D11DeviceContext_PSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_camera_buffer);
    bind_sea();
    ID3D11DeviceContext_PSSetShader(g_context, g_distance_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
    wsmod_d3d11_predication_restore(g_context, &held);
}

/// Makes a texture with a pixel for each cell.
///
/// @param device   The device.
/// @param format   Its format.
/// @param texture  Receives it.
/// @param view     Receives a view of it.
/// @return What Direct3D returned.
static HRESULT make_cells(ID3D11Device* device, const DXGI_FORMAT format, ID3D11Texture2D** texture,
                          ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_SEA_CELLS_ACROSS, .Height = WSMOD_SEA_CELLS_ACROSS, .MipLevels = 1, .ArraySize = 1,
            .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, texture);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)*texture, nullptr, view);
    }
    return hr;
}

/// Makes a picture of one pixel.
///
/// @param device  The device.
/// @param color   Its color.
/// @param view    Receives it.
/// @return What Direct3D returned.
static HRESULT make_pixel(ID3D11Device* device, const float color[4], ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = color, .SysMemPitch = 4 * sizeof color[0]};
    ID3D11Texture2D* texture = nullptr;
    HRESULT hr = wsmod_d3d11_create_texture_2d(device, &desc, &data, &texture);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, nullptr, view);
    }
    WSMOD_RELEASE(texture);
    return hr;
}

/// Makes a depth-stencil state that goes by the marks.
///
/// @param device  The device.
/// @param read    Which marks it looks at.
/// @param asks    How they have to compare with the reference.
/// @param pass    What becomes of both marks where something is drawn.
/// @param depth   What is drawn by its depth; D3D11_COMPARISON_ALWAYS: all, and its depth is written.
/// @param state   Receives it.
/// @return What Direct3D returned.
static HRESULT make_state(ID3D11Device* device, const UINT8 read, const D3D11_COMPARISON_FUNC asks,
                          const D3D11_STENCIL_OP pass, const D3D11_COMPARISON_FUNC depth,
                          ID3D11DepthStencilState** state) {
    const bool written = depth == D3D11_COMPARISON_ALWAYS;
    const D3D11_DEPTH_STENCILOP_DESC marks = {
            .StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = pass,
            .StencilFunc = asks,
        };
    const D3D11_DEPTH_STENCIL_DESC desc = {
            .DepthEnable = TRUE, .DepthWriteMask = written ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
            .DepthFunc = depth, .StencilEnable = TRUE, .StencilReadMask = read, .StencilWriteMask = BOTH_MARKS,
            .FrontFace = marks, .BackFace = marks,
        };
    return ID3D11Device_CreateDepthStencilState(device, &desc, state);
}

/// Makes the pictures OceanPS reads the mix of the waves from, and how it reads them. It takes the first three kinds as
/// the first picture and what the second is off a middle gray, the last kind as what they leave; and all of them as
/// strong as the first picture's last number says.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_mix(ID3D11Device* device) {
    static constexpr float NONE[4] = {};
    static constexpr float NO_CHANGE[4] = {15.0f / 31.0f, 31.0f / 63.0f, 15.0f / 31.0f, 1.0f};
    static constexpr float NO_TINT[4] = {0.5f, 0.5f, 0.5f, 0.5f}; // it is doubled
    const D3D11_SAMPLER_DESC smooth = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    HRESULT hr = make_pixel(device, NONE, &g_no_waves);
    if (SUCCEEDED(hr)) {
        hr = make_pixel(device, NO_CHANGE, &g_no_change);
    }
    if (SUCCEEDED(hr)) {
        hr = make_pixel(device, NO_TINT, &g_no_tint);
    }
    if (SUCCEEDED(hr)) {
        hr = make_cells(device, DXGI_FORMAT_R8G8B8A8_UNORM, &g_shares, &g_shares_view);
    }
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateSamplerState(device, &smooth, &g_smooth);
    }
    return hr;
}

/// Makes the shaders.
///
/// @param device  The device.
/// @return What Direct3D returned.
static HRESULT make_shaders(ID3D11Device* device) {
    HRESULT hr = wsmod_d3d11_create_pixel_shader(device, sea_distance_ps, sizeof sea_distance_ps, &g_distance_pixel);
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, sea_land_ps, sizeof sea_land_ps, &g_land_pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_pixel_shader(device, sea_hidden_ps, sizeof sea_hidden_ps, &g_hidden_pixel);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_create_vertex_shader(device, sea_surface_vs, sizeof sea_surface_vs, &g_surface_vertex);
    }
    return hr;
}

/// Shaders, buffers, the textures, and the states.
bool wsmod_sea_drawing_init(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    HRESULT hr = wsmod_d3d11_fullscreen_make(device, &g_fullscreen) ? S_OK : E_FAIL;
    if (SUCCEEDED(hr)) {
        hr = make_shaders(device);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_constants_make(device, sizeof(WSModFarConstants), &g_camera_buffer);
    }
    if (SUCCEEDED(hr)) {
        hr = wsmod_d3d11_constants_make(device, sizeof(SeaConstants), &g_sea_buffer);
    }
    if (SUCCEEDED(hr)) {
        hr = make_cells(device, DXGI_FORMAT_R8_UINT, &g_cells, &g_cells_view);
    }
    if (SUCCEEDED(hr)) {
        hr = make_state(device, WATER_MARK, D3D11_COMPARISON_NOT_EQUAL, D3D11_STENCIL_OP_REPLACE,
                        D3D11_COMPARISON_LESS_EQUAL, &g_mark);
    }
    if (SUCCEEDED(hr)) {
        hr = make_state(device, BOTH_MARKS, D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_ZERO,
                        D3D11_COMPARISON_LESS_EQUAL, &g_unmark); // the triangle over the screen is nearest of all
    }
    if (SUCCEEDED(hr)) { // the depth as well: the game's waves write theirs
        hr = make_state(device, BOTH_MARKS, D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS,
                        &g_marked);
    }
    if (SUCCEEDED(hr)) {
        hr = make_mix(device);
    }
    if (FAILED(hr)) {
        wsmod_log("distance_render: could not make what the far sea is drawn with (0x%08lx): it ends at the view "
                  "distance", (unsigned long)hr);
        return false;
    }
    g_context = immediate;
    g_context1 = wsmod_d3d11_context1(immediate);
    return true;
}

/// The whole texture.
void wsmod_sea_drawing_set_cells(const WSModSeaMap* map) {
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_cells, 0, nullptr, map->around,
                                          sizeof map->around[0], 0);
}

/// The whole texture.
void wsmod_sea_drawing_set_shares(const WSModSeaShares shares) {
    ID3D11DeviceContext_UpdateSubresource(g_context, (ID3D11Resource*)g_shares, 0, nullptr, shares, sizeof shares[0],
                                          0);
}

/// Into the targets that the game has just drawn its own sea into.
bool wsmod_sea_drawing_put_distance(WSModFarConstants* camera, const WSModSeaPlace* place) {
    Targets targets = {};
    bool drawn = false;
    if (take_targets(&targets)) {
        SeaConstants sea = {.first_cell = {place->first_cell[0], place->first_cell[1], (float)place->kind}};
        memcpy(sea.shares_place, place->shares_place, sizeof sea.shares_place);
        camera->screen[0] = 1.0f / (float)targets.width;
        camera->screen[1] = 1.0f / (float)targets.height;
        if (wsmod_d3d11_constants_write(g_context, g_camera_buffer, camera, sizeof *camera) &&
            wsmod_d3d11_constants_write(g_context, g_sea_buffer, &sea, sizeof sea)) {
            put_distance(&targets);
            drawn = true;
        }
    }
    WSMOD_RELEASE(targets.water);
    WSMOD_RELEASE(targets.surface);
    return drawn;
}

/// With all of the game's still bound but for the shader that makes the corners.
void wsmod_sea_drawing_surface(const bool waves) {
    constexpr WSModD3D11PassSlots slots = {
            .textures = {.first = MIX_SLOT, .count = TINT_SLOT - MIX_SLOT + 1},
            .samplers = {.first = MIX_SLOT, .count = 1},
        };
    WSModD3D11PassState saved;
    WSModD3D11Predication held;
    wsmod_d3d11_predication_lift(g_context, &held);
    wsmod_d3d11_pass_state_save(g_context, g_context1, &slots, &saved);
    // the cell's are for that cell alone
    ID3D11ShaderResourceView* const mix[2] = {waves ? g_shares_view : g_no_waves, g_no_change};
    ID3D11DeviceContext_PSSetShaderResources(g_context, MIX_SLOT, 2, mix);
    ID3D11DeviceContext_PSSetSamplers(g_context, MIX_SLOT, 1, &g_smooth);
    ID3D11DeviceContext_PSSetShaderResources(g_context, TINT_SLOT, 1, &g_no_tint);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, WSMOD_FAR_CONSTANTS_SLOT, 1, &g_camera_buffer);
    ID3D11DeviceContext_VSSetConstantBuffers(g_context, SEA_SLOT, 1, &g_sea_buffer);
    ID3D11DeviceContext_VSSetShader(g_context, g_surface_vertex, nullptr, 0);
    ID3D11DeviceContext_IASetInputLayout(g_context, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_RSSetState(g_context, g_fullscreen.raster); // seen from either side
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_marked, BOTH_MARKS);
    wsmod_d3d11_draw(g_context, 4, 0);
    wsmod_d3d11_pass_state_restore(g_context, g_context1, &saved);
    wsmod_d3d11_predication_restore(g_context, &held);
}

/// As the game made it.
ID3D11ShaderResourceView* wsmod_sea_drawing_distance() {
    return g_distance;
}

/// Near and far: the near sea hides the bed as well.
void wsmod_sea_drawing_put_in_land() {
    bind_sea();
    ID3D11DeviceContext_PSSetShader(g_context, g_land_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
}

/// A pass over the whole screen, of which the graphics card leaves out all that does not have our marks.
void wsmod_sea_drawing_unmark(ID3D11ShaderResourceView* land_depth) {
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_marks, &width, &height);
    ID3D11ShaderResourceView* const read[2] = {g_cells_view, land_depth};
    ID3D11ShaderResourceView* const nothing[2] = {};
    wsmod_d3d11_set_targets(g_context, 0, nullptr, g_marks);
    wsmod_d3d11_fullscreen_bind(g_context, &g_fullscreen, width, height);
    ID3D11DeviceContext_OMSetDepthStencilState(g_context, g_unmark, BOTH_MARKS);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 2, read);
    ID3D11DeviceContext_PSSetShader(g_context, g_hidden_pixel, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(g_context);
    ID3D11DeviceContext_PSSetShaderResources(g_context, CELLS_SLOT, 2, nothing);
}
