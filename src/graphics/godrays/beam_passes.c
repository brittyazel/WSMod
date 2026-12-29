// beam_passes.c - the passes' shaders and textures, and the passes (see beam_passes.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "beam_passes.h"

#include "beam_sizes.h"
#include "godrays_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/lighting_draw.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <stdint.h>
#include <string.h>

/// godrays.hlsl's cbuffer Beams.
typedef struct {
    WSModBeamLook look; ///< Its strength in the light there is.
    float feet_m;
    float light_kept;
    float noise;
} Constants;

static_assert(sizeof(Constants) == 32, "it is two rows");

/// The passes, in the order they are drawn in.
typedef enum { MARCH, BLUR, SHRINK, ALONG, ACROSS, DOWN, COLOR, ADD, PASSES } Pass;

/// Their shaders.
static const struct {
    const void* bytecode;
    SIZE_T size;
} SHADERS[PASSES] = {
        [MARCH] = {godrays_march_ps, sizeof godrays_march_ps}, [BLUR] = {godrays_blur_ps, sizeof godrays_blur_ps},
        [SHRINK] = {godrays_shrink_ps, sizeof godrays_shrink_ps},
        [ALONG] = {godrays_along_ps, sizeof godrays_along_ps},
        [ACROSS] = {godrays_across_ps, sizeof godrays_across_ps}, [DOWN] = {godrays_down_ps, sizeof godrays_down_ps},
        [COLOR] = {godrays_color_ps, sizeof godrays_color_ps}, [ADD] = {godrays_add_ps, sizeof godrays_add_ps},
    };

/// The passes' own slots: b2 for the constants, t10 for what the pass before made, t11 and s10 for the soft copy.
static constexpr UINT CONSTANTS_SLOT = 2;
static constexpr UINT BEFORE_SLOT = 10;
static constexpr UINT AROUND_SLOT = 11;
static constexpr UINT SMOOTH_SLOT = 10;
/// The soft copy's pixels are this many of the picture's, each way.
static constexpr UINT SOFT_PIXELS = WSMOD_BEAM_PIXELS * WSMOD_BEAM_SHRINK;
/// What working them out changes. The game's depth, map, and sampler stay where they are.
static const WSModD3D11PassSlots WORK_SLOTS = {
        .constants = {.first = CONSTANTS_SLOT, .count = 1}, .textures = {.first = BEFORE_SLOT, .count = 2},
        .samplers = {.first = SMOOTH_SLOT, .count = 1},
    };
/// What adding them changes: Direct3D empties t0, the light, as it becomes the target.
static const WSModD3D11PassSlots ADD_SLOTS = {
        .constants = {.first = CONSTANTS_SLOT, .count = 1}, .textures = {.first = 0, .count = 1},
    };
static const WSModD3D11PassSlots ADD_BEFORE_SLOTS = {.textures = {.first = BEFORE_SLOT, .count = 1}};

/// Passes that can be timed before the GPU has finished the first.
static constexpr size_t TIMINGS = 16;

/// A texture a pass draws into.
typedef struct {
    ID3D11RenderTargetView* target;
    ID3D11ShaderResourceView* view;
} Drawn;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1;

static struct {
    bool made;
    bool broken;
    WSModD3D11Fullscreen fullscreen;
    ID3D11PixelShader* shaders[PASSES];
    ID3D11BlendState* adding;
    ID3D11SamplerState* smooth;
    ID3D11Buffer* constants;
    UINT width; ///< The picture's size the textures are for.
    UINT height;
    Drawn marched; ///< Half that size: march_ps's result, and at last the smooth one.
    Drawn blurred;
    Drawn soft[2]; ///< Much smaller: [0] made small, and at last soft; [1] softened one way.
    Drawn beams; ///< The whole size: the light to add.
} g_res;

static WSModBeamLook g_look; ///< In full light.
static Constants g_constants; ///< Of this frame,
static Constants g_sent; ///< and as the GPU has them.
static bool g_worked_out; ///< In this frame.
static bool g_said;

static WSModGpuTimer* g_timer;
static double g_cost_ms; ///< Summed since the last line.
static unsigned g_frames;
static uint64_t g_next_log_ms;

/// Releases a texture's views.
///
/// @param drawn  The texture.
static void release_drawn(Drawn* drawn) {
    WSMOD_RELEASE_CLEAR(drawn->target);
    WSMOD_RELEASE_CLEAR(drawn->view);
}

/// Makes the shaders.
///
/// @return False if one could not be made.
static bool make_shaders() {
    for (size_t pass = 0; pass < PASSES; pass++) {
        if (FAILED(wsmod_d3d11_create_pixel_shader(g_device, SHADERS[pass].bytecode, SHADERS[pass].size,
            &g_res.shaders[pass]))) {
            return false;
        }
    }
    return true;
}

/// Makes the shaders, states, and the constants' buffer the first time.
///
/// @return False if any of them failed, now or before (logged then).
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    const D3D11_BUFFER_DESC constants = {
            .ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_BLEND_DESC adding = {
            .RenderTarget[0] = {
                .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE,
                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO,
                .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
                D3D11_COLOR_WRITE_ENABLE_BLUE,
            },
        };
    const D3D11_SAMPLER_DESC smooth = {
            .Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    const bool made = wsmod_d3d11_fullscreen_make(g_device, &g_res.fullscreen) && make_shaders() &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g_device, &smooth, &g_res.smooth)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &adding, &g_res.adding)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &constants, nullptr, &g_res.constants));
    if (!made) {
        wsmod_log("godrays: could not make the shaders or states: there are no beams");
        g_res.broken = true;
        wsmod_d3d11_fullscreen_release(&g_res.fullscreen);
        for (size_t pass = 0; pass < PASSES; pass++) {
            WSMOD_RELEASE_CLEAR(g_res.shaders[pass]);
        }
        WSMOD_RELEASE_CLEAR(g_res.smooth);
        WSMOD_RELEASE_CLEAR(g_res.adding);
        WSMOD_RELEASE_CLEAR(g_res.constants);
    }
    return made;
}

/// Our textures for a picture's size, made again when that changes.
///
/// @param width   The picture's width.
/// @param height  Its height.
/// @return False if they cannot be made, now or the last time for that size (logged then).
static bool have_textures(const UINT width, const UINT height) {
    if (width == g_res.width && height == g_res.height) {
        return g_res.beams.view != nullptr;
    }
    release_drawn(&g_res.marched);
    release_drawn(&g_res.blurred);
    release_drawn(&g_res.soft[0]);
    release_drawn(&g_res.soft[1]);
    release_drawn(&g_res.beams);
    g_res.width = width;
    g_res.height = height;
    const UINT half_width = (width + WSMOD_BEAM_PIXELS - 1) / WSMOD_BEAM_PIXELS;
    const UINT half_height = (height + WSMOD_BEAM_PIXELS - 1) / WSMOD_BEAM_PIXELS;
    const UINT soft_width = (width + SOFT_PIXELS - 1) / SOFT_PIXELS;
    const UINT soft_height = (height + SOFT_PIXELS - 1) / SOFT_PIXELS;
    const bool made = wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R16G16_FLOAT, soft_width, soft_height,
                                             &g_res.soft[0].target, &g_res.soft[0].view) &&
        wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R16G16_FLOAT, soft_width, soft_height, &g_res.soft[1].target,
                               &g_res.soft[1].view) &&
        wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R16G16B16A16_FLOAT, half_width, half_height, &g_res.marched.target,
                               &g_res.marched.view) &&
        wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R16G16B16A16_FLOAT, half_width, half_height, &g_res.blurred.target,
                               &g_res.blurred.view) &&
        wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R11G11B10_FLOAT, width, height, &g_res.beams.target,
                               &g_res.beams.view);
    if (!made) {
        release_drawn(&g_res.beams); // marks the size as unusable
        wsmod_log("godrays: could not make the %ux%u textures: there are no beams", width, height);
    }
    return made;
}

/// The size of the picture a lighting draw lights, if it lights all of it by the game's hardware depth.
///
/// @param context  The immediate context, at the draw.
/// @param width    Receives the width.
/// @param height   Receives the height.
/// @return False for any other draw: the water's (its depth is another texture), a portrait's (a corner of it).
static bool lights_the_picture(ID3D11DeviceContext* context, UINT* width, UINT* height) {
    D3D11_TEXTURE2D_DESC desc = {};
    ID3D11ShaderResourceView* depth = wsmod_lighting_draw_depth(context, &desc);
    ID3D11ShaderResourceView* map = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 9, 1, &map);
    const bool whole = depth && map && wsmod_lighting_draw_covers(context, desc.Width, desc.Height);
    WSMOD_RELEASE(depth);
    WSMOD_RELEASE(map);
    *width = desc.Width;
    *height = desc.Height;
    return whole;
}

/// By the first of its kind; how large the picture is does not matter here.
bool wsmod_beam_passes_sees_map(ID3D11DeviceContext* context) {
    UINT width;
    UINT height;
    return lights_the_picture(context, &width, &height);
}

/// Draws one pass over all of a texture.
///
/// @param context  The immediate context, with the full-screen triangle bound.
/// @param pass     Which.
/// @param before   What it reads as t10. May be nullptr.
/// @param into     What it draws into.
static void draw_pass(ID3D11DeviceContext* context, const Pass pass, ID3D11ShaderResourceView* before,
                      const Drawn* into) {
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)into->view, &width, &height);
    wsmod_d3d11_fullscreen_size(context, width, height);
    wsmod_d3d11_set_targets(context, 1, &into->target, nullptr); // first: what it reads was the last pass's target
    ID3D11DeviceContext_PSSetShaderResources(context, BEFORE_SLOT, 1, &before);
    ID3D11DeviceContext_PSSetShader(context, g_res.shaders[pass], nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);
}

/// Sends the constants to the GPU if they have changed.
///
/// @param context  The immediate context.
static void send_constants(ID3D11DeviceContext* context) {
    if (memcmp(&g_constants, &g_sent, sizeof g_sent) != 0) {
        ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_res.constants, 0, nullptr, &g_constants, 0,
                                              0);
        g_sent = g_constants;
    }
}

/// Along the lines of sight, the pattern averaged out, the soft copy, and the light at full size.
void wsmod_beam_passes_work_out(ID3D11DeviceContext* context, const WSModBeamFrame* frame) {
    UINT width = 0;
    UINT height = 0;
    const float strength = g_look.strength * frame->light_share;
    if (!(strength > 0.0f) || g_worked_out || !lights_the_picture(context, &width, &height)) {
        return;
    }
    if (!make_objects() || !have_textures(width, height)) {
        return;
    }
    const int timing = wsmod_gpu_timer_begin(g_timer, context);
    g_constants.look = g_look;
    g_constants.look.strength = strength;
    g_constants.feet_m = frame->feet_m;
    g_constants.light_kept = frame->light_kept;
    send_constants(context);
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(context, g_context1, &WORK_SLOTS, &saved);
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(context, &g_res.fullscreen, width, height);
    ID3D11DeviceContext_OMSetBlendState(context, nullptr, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_res.constants);
    ID3D11DeviceContext_PSSetSamplers(context, SMOOTH_SLOT, 1, &g_res.smooth);
    draw_pass(context, MARCH, nullptr, &g_res.marched);
    draw_pass(context, BLUR, g_res.marched.view, &g_res.blurred);
    draw_pass(context, SHRINK, g_res.marched.view, &g_res.soft[0]);
    draw_pass(context, ALONG, g_res.blurred.view, &g_res.marched); // what was in there has been read
    draw_pass(context, ACROSS, g_res.soft[0].view, &g_res.soft[1]);
    draw_pass(context, DOWN, g_res.soft[1].view, &g_res.soft[0]);
    // the target first: Direct3D leaves a slot empty while its texture is one
    wsmod_d3d11_set_targets(context, 1, &g_res.beams.target, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(context, AROUND_SLOT, 1, &g_res.soft[0].view);
    draw_pass(context, COLOR, g_res.marched.view, &g_res.beams);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved);
    wsmod_gpu_timer_end(g_timer, context, timing);
    g_worked_out = true;
}

/// Makes a view to draw into one of the game's light targets. It is made each time: one kept would keep the game's
/// texture in memory after the game itself has let it go.
///
/// @param light    The game's view to read it.
/// @param texture  The texture.
/// @return The view, with a reference for the caller, or nullptr if it cannot be made.
static ID3D11RenderTargetView* make_light_target(ID3D11ShaderResourceView* light, ID3D11Texture2D* texture) {
    D3D11_SHADER_RESOURCE_VIEW_DESC read;
    ID3D11ShaderResourceView_GetDesc(light, &read);
    const D3D11_RENDER_TARGET_VIEW_DESC desc = {
            .Format = read.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    ID3D11RenderTargetView* target = nullptr;
    if (FAILED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)texture, &desc, &target))) {
        return nullptr;
    }
    return target;
}

/// One pass into the light, the size of the beams.
void wsmod_beam_passes_add(ID3D11DeviceContext* context, ID3D11ShaderResourceView* light) {
    if (!g_worked_out || !light) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    const bool same_size = texture && desc.Width == g_res.width && desc.Height == g_res.height;
    const bool fits = same_size && desc.SampleDesc.Count == 1 && (desc.BindFlags & D3D11_BIND_RENDER_TARGET) != 0;
    ID3D11RenderTargetView* target = fits ? make_light_target(light, texture) : nullptr;
    WSMOD_RELEASE(texture);
    if (!target) {
        return;
    }
    g_worked_out = false; // once a frame
    g_constants.noise = desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 0.0f : 1.0f / 255.0f;
    send_constants(context);
    const int timing = wsmod_gpu_timer_begin(g_timer, context);
    WSModD3D11PassState saved;
    WSModD3D11PassState saved_before;
    wsmod_d3d11_pass_state_save(context, g_context1, &ADD_SLOTS, &saved);
    wsmod_d3d11_pass_state_save(context, g_context1, &ADD_BEFORE_SLOTS, &saved_before);
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(context, &g_res.fullscreen, g_res.width, g_res.height);
    ID3D11DeviceContext_OMSetBlendState(context, g_res.adding, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(context, CONSTANTS_SLOT, 1, &g_res.constants);
    wsmod_d3d11_set_targets(context, 1, &target, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(context, BEFORE_SLOT, 1, &g_res.beams.view);
    ID3D11DeviceContext_PSSetShader(context, g_res.shaders[ADD], nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved_before);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved); // last: the light can be read once it is no target
    WSMOD_RELEASE(target);
    wsmod_gpu_timer_end(g_timer, context, timing);
    if (!g_said) {
        g_said = true;
        wsmod_log("godrays: drawing beams into the light, %ux%u (format %d)", g_res.width, g_res.height,
                  (int)desc.Format);
    }
}

/// Sums a finished timing.
///
/// @param slot     Unused.
/// @param ms       How long the passes took.
/// @param context  Unused.
static void timed([[maybe_unused]] const int slot, const double ms, [[maybe_unused]] void* context) {
    g_cost_ms += ms;
}

/// Also takes the timings that are ready, and logs them now and then.
void wsmod_beam_passes_frame_end(ID3D11DeviceContext* context) {
    g_worked_out = false;
    if (!g_timer) {
        return;
    }
    wsmod_gpu_timer_collect(g_timer, context, timed, nullptr);
    g_frames++;
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_log_ms) {
        if (g_next_log_ms != 0) {
            wsmod_log("godrays: %.3f ms of the GPU a frame (%u frames)", g_cost_ms / g_frames, g_frames);
        }
        g_next_log_ms = now_ms + WSMOD_LOG_INTERVAL_MS;
        g_cost_ms = 0;
        g_frames = 0;
    }
}

/// Sent with the next frame's passes.
void wsmod_beam_passes_set_look(const WSModBeamLook* look) {
    g_look = *look;
}

/// Keeps them.
void wsmod_beam_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, const bool log_cost) {
    g_device = device;
    g_context1 = context1;
    g_timer = log_cost ? wsmod_gpu_timer_create(device, TIMINGS, "godrays") : nullptr;
}
