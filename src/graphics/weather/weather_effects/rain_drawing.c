// rain_drawing.c - see rain_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "rain_drawing.h"

#include "rain_shaders.h"

#include "../../../platform/com.h"
#include "../../../platform/d3d11/constants.h"
#include "../../../platform/d3d11/full_state.h"
#include "../../../platform/d3d11/fullscreen.h"
#include "../../../platform/d3d11/hooks.h"
#include "../../../platform/d3d11/lighting_draw.h"
#include "../../../platform/d3d11/textures.h"
#include "../../../platform/d3d11/timer.h"
#include "../../../platform/log.h"
#include "../../../utils/interval.h"

static_assert(sizeof(WSModRainRows) % 16 == 0, "whole rows, or Windows' Direct3D refuses the buffer");

/// rain.hlsl's own slots.
static constexpr UINT CONSTANTS_SLOT = 11;
static constexpr UINT DEPTH_SLOT = 10;
static constexpr UINT ROOFS_SLOT = 11;
static constexpr UINT CORNERS = 6; ///< Of a drop, and of a splash.
static constexpr size_t TIMINGS = 16;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1;

static struct {
    bool made;
    bool broken;
    WSModD3D11Fullscreen states; ///< No culling, and no depth: the shader looks that up itself.
    ID3D11VertexShader* vertex;
    ID3D11PixelShader* pixel;
    ID3D11VertexShader* splash_vertex;
    ID3D11PixelShader* splash_pixel;
    ID3D11BlendState* over;
    ID3D11Buffer* constants;
    WSModD3D11FullState* games;
    ID3D11Texture2D* roofs;
    ID3D11ShaderResourceView* roofs_view;
} g_res;

static ID3D11ShaderResourceView* g_depth; ///< This frame's, held until it ends.
static UINT g_depth_width;
static UINT g_depth_height;

static WSModGpuTimer* g_timer;
static double g_cost_ms; ///< Summed since the last line.
static unsigned g_frames;
static uint64_t g_next_log_ms;

/// Makes all that is drawn with, the first time.
///
/// @return False if any of it failed, now or before (logged then).
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    const D3D11_BLEND_DESC over = {
            .RenderTarget[0] = {
                .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA,
                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO,
                .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
                D3D11_COLOR_WRITE_ENABLE_BLUE,
            },
        };
    g_res.games = wsmod_d3d11_full_state_create();
    const bool made = g_context1 && g_res.games && wsmod_d3d11_fullscreen_make(g_device, &g_res.states) &&
        SUCCEEDED(wsmod_d3d11_create_vertex_shader(g_device, rain_vs, sizeof rain_vs, &g_res.vertex)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, rain_ps, sizeof rain_ps, &g_res.pixel)) &&
        SUCCEEDED(wsmod_d3d11_create_vertex_shader(g_device, splash_vs, sizeof splash_vs, &g_res.splash_vertex)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, splash_ps, sizeof splash_ps, &g_res.splash_pixel)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &over, &g_res.over)) &&
        SUCCEEDED(wsmod_d3d11_constants_make(g_device, sizeof(WSModRainRows), &g_res.constants));
    if (!made) {
        wsmod_log("weather: could not make what the rain is drawn with: there is none");
        g_res.broken = true;
    }
    return made;
}

/// Makes the texture for the map of roofs.
///
/// @return False if it cannot be made.
static bool make_roofs() {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = WSMOD_ROOF_TEXELS, .Height = WSMOD_ROOF_TEXELS, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        };
    return SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_res.roofs)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_res.roofs, nullptr,
                                                        &g_res.roofs_view));
}

/// Tries to make the texture once.
bool wsmod_rain_drawing_take_roofs(ID3D11DeviceContext* context, const WSModRoofMap* roofs) {
    static bool tried;
    if (!tried) {
        tried = true;
        if (!make_roofs()) {
            wsmod_log("weather: could not make a texture for the map of roofs: they do not keep the rain out");
        }
    }
    if (!g_res.roofs_view) {
        return false;
    }
    constexpr UINT row_bytes = WSMOD_ROOF_TEXELS * sizeof(float);
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_res.roofs, 0, nullptr, roofs->heights, row_bytes,
                                          0);
    return true;
}

/// Lets go of the depth.
static void drop_depth() {
    WSMOD_RELEASE_CLEAR(g_depth);
}

/// The first of a frame that is whole.
void wsmod_rain_drawing_keep_depth(ID3D11DeviceContext* context) {
    if (g_depth) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc = {};
    ID3D11ShaderResourceView* depth = wsmod_lighting_draw_depth(context, &desc);
    if (depth && wsmod_lighting_draw_covers(context, desc.Width, desc.Height)) {
        g_depth = depth;
        g_depth_width = desc.Width;
        g_depth_height = desc.Height;
        return;
    }
    WSMOD_RELEASE(depth);
}

/// By their sizes, and whether the light can be drawn into.
UINT wsmod_rain_drawing_ready(ID3D11ShaderResourceView* light) {
    if (!g_depth || !light) {
        return 0;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    const bool fits = texture && desc.Width == g_depth_width && desc.Height == g_depth_height &&
        desc.SampleDesc.Count == 1 && (desc.BindFlags & D3D11_BIND_RENDER_TARGET) != 0;
    WSMOD_RELEASE(texture);
    return fits ? desc.Height : 0;
}

/// Makes a view to draw into the light. Each time: one kept would keep the game's texture when it has let it go.
///
/// @param light  The game's view to read it.
/// @return The view, with a reference for the caller, or nullptr.
static ID3D11RenderTargetView* make_target(ID3D11ShaderResourceView* light) {
    D3D11_SHADER_RESOURCE_VIEW_DESC read;
    ID3D11ShaderResourceView_GetDesc(light, &read);
    const D3D11_RENDER_TARGET_VIEW_DESC desc = {
            .Format = read.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(light, &resource);
    ID3D11RenderTargetView* target = nullptr;
    const HRESULT made = ID3D11Device_CreateRenderTargetView(g_device, resource, &desc, &target);
    WSMOD_RELEASE(resource);
    return SUCCEEDED(made) ? target : nullptr;
}

/// Draws some of the rain.
///
/// @param context  The immediate context, with all else bound.
/// @param vertex   The shader of its corners.
/// @param pixel    And of its pixels.
/// @param count    How many there are, of six corners each.
static void draw(ID3D11DeviceContext* context, ID3D11VertexShader* vertex, ID3D11PixelShader* pixel,
                 const uint32_t count) {
    if (count == 0) {
        return;
    }
    ID3D11DeviceContext_VSSetShader(context, vertex, nullptr, 0);
    ID3D11DeviceContext_PSSetShader(context, pixel, nullptr, 0);
    wsmod_d3d11_draw(context, count * CORNERS, 0);
}

/// The splashes with one draw, then all drops with another, over what is there.
void wsmod_rain_drawing_draw(ID3D11DeviceContext* context, ID3D11ShaderResourceView* light, const WSModRainRows* rows,
                             const WSModRainAmount amount) {
    const bool nothing = amount.drops == 0 && amount.splashes == 0;
    if (nothing || !g_depth || !make_objects() ||
        !wsmod_d3d11_constants_write(context, g_res.constants, rows, sizeof *rows)) {
        return;
    }
    ID3D11RenderTargetView* target = make_target(light);
    if (!target) {
        return;
    }
    const int timing = wsmod_gpu_timer_begin(g_timer, context);
    wsmod_d3d11_full_state_read(g_res.games, g_context1);
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(context, &g_res.states, g_depth_width, g_depth_height);
    wsmod_d3d11_set_targets(context, 1, &target, nullptr);
    ID3D11DeviceContext_VSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_res.constants);
    ID3D11DeviceContext_PSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_res.constants);
    ID3D11DeviceContext_VSSetShaderResources(context, DEPTH_SLOT, 1, &g_depth);
    ID3D11DeviceContext_VSSetShaderResources(context, ROOFS_SLOT, 1, &g_res.roofs_view);
    ID3D11DeviceContext_PSSetShaderResources(context, DEPTH_SLOT, 1, &g_depth);
    ID3D11DeviceContext_OMSetBlendState(context, g_res.over, no_factor, 0xffffffff);
    draw(context, g_res.splash_vertex, g_res.splash_pixel, amount.splashes);
    draw(context, g_res.vertex, g_res.pixel, amount.drops);
    // the light can be bound to be read again only once it is no target
    wsmod_d3d11_set_targets(context, 0, nullptr, nullptr);
    wsmod_d3d11_full_state_write(g_res.games, g_context1, WSMOD_D3D11_FULL_STATE_ONTO_ANY);
    wsmod_d3d11_full_state_clear(g_res.games);
    wsmod_gpu_timer_end(g_timer, context, timing);
    WSMOD_RELEASE(target);
    drop_depth(); // once a frame
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("weather: drawing rain, %u drops and %u splashes, %ux%u", amount.drops, amount.splashes,
                  g_depth_width, g_depth_height);
    }
}

/// Sums a finished timing.
///
/// @param slot     Unused.
/// @param ms       How long the drawing took.
/// @param context  Unused.
static void timed([[maybe_unused]] const int slot, const double ms, [[maybe_unused]] void* context) {
    g_cost_ms += ms;
}

/// Also takes the timings that are ready, and logs them now and then.
void wsmod_rain_drawing_frame_end(ID3D11DeviceContext* context) {
    drop_depth();
    if (!g_timer || !context) {
        return;
    }
    wsmod_gpu_timer_collect(g_timer, context, timed, nullptr);
    g_frames++;
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_log_ms) {
        if (g_next_log_ms != 0 && g_cost_ms > 0.0) {
            wsmod_log("weather: the rain took %.3f ms of the GPU a frame (%u frames)", g_cost_ms / g_frames, g_frames);
        }
        g_next_log_ms = now_ms + WSMOD_LOG_INTERVAL_MS;
        g_cost_ms = 0.0;
        g_frames = 0;
    }
}

/// Keeps them.
void wsmod_rain_drawing_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, const bool log_cost) {
    g_device = device;
    g_context1 = context1;
    g_timer = log_cost ? wsmod_gpu_timer_create(device, TIMINGS, "weather") : nullptr;
}
