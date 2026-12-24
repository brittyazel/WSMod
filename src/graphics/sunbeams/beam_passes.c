// beam_passes.c - the passes' shaders and textures, and the passes (see beam_passes.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "beam_passes.h"

#include "sunbeams_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static_assert(sizeof(WSModBeamLook) == 32, "sunbeams.hlsl's cbuffer Beams is two rows");

/// The passes' own slots: b2 for the look, t10 for what the pass before made, t11 and s10 for the soft copy.
static constexpr UINT LOOK_SLOT = 2;
static constexpr UINT BEFORE_SLOT = 10;
static constexpr UINT AROUND_SLOT = 11;
static constexpr UINT SMOOTH_SLOT = 10;
/// The soft copy's pixels are this many of the picture's, each way: twice sunbeams.hlsl's SHRINK.
static constexpr UINT SOFT_PIXELS = 16;
/// What working them out changes. The game's depth, map and sampler stay where they are.
static const WSModD3D11PassSlots WORK_SLOTS = {
        .constants = {.first = LOOK_SLOT, .count = 1}, .textures = {.first = BEFORE_SLOT, .count = 2},
        .samplers = {.first = SMOOTH_SLOT, .count = 1},
    };
/// What adding them changes: Direct3D empties t0, the light, as it becomes the target.
static const WSModD3D11PassSlots ADD_SLOTS = {
        .constants = {.first = LOOK_SLOT, .count = 1}, .textures = {.first = 0, .count = 1},
    };
static const WSModD3D11PassSlots ADD_BEFORE_SLOTS = {.textures = {.first = BEFORE_SLOT, .count = 1}};

/// Passes that can be timed before the GPU has finished the first.
static constexpr size_t TIMINGS = 16;
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

/// The light targets a view to draw into is kept for: the game takes turns between two.
static constexpr size_t LIGHTS = 3;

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
    ID3D11PixelShader* march;
    ID3D11PixelShader* blur;
    ID3D11PixelShader* along;
    ID3D11PixelShader* shrink;
    ID3D11PixelShader* across;
    ID3D11PixelShader* down;
    ID3D11PixelShader* color;
    ID3D11PixelShader* add;
    ID3D11BlendState* adding;
    ID3D11BlendState* replacing;
    ID3D11SamplerState* smooth;
    ID3D11Buffer* look;
    UINT width; ///< The picture's size the textures are for.
    UINT height;
    Drawn marched; ///< Half that size: march_ps's result, and at last the smooth one.
    Drawn blurred;
    Drawn soft[2]; ///< Much smaller: [0] made small, and at last soft; [1] softened one way.
    Drawn beams; ///< The whole size: the light to add.
    ID3D11RenderTargetView* lights[LIGHTS]; ///< Of the game's light targets, the last one used first.
} g_res;

static WSModBeamLook g_look;
static bool g_look_sent;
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

/// Makes the shaders, states and the look's buffer the first time.
///
/// @return False if any of them failed, now or before (logged then).
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    const D3D11_BUFFER_DESC look = {
            .ByteWidth = sizeof(WSModBeamLook), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    constexpr UINT8 rgb = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
        D3D11_COLOR_WRITE_ENABLE_BLUE;
    const D3D11_BLEND_DESC adding = {
            .RenderTarget[0] = {
                .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE,
                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO,
                .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                .RenderTargetWriteMask = rgb,
            },
        };
    const D3D11_BLEND_DESC replacing = {
            .RenderTarget[0] = {
                .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD,
                .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO,
                .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = rgb,
            },
        };
    const D3D11_SAMPLER_DESC smooth = {
            .Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    const bool made = wsmod_d3d11_fullscreen_make(g_device, &g_res.fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_march_ps, sizeof sunbeams_march_ps,
            &g_res.march)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_blur_ps, sizeof sunbeams_blur_ps,
            &g_res.blur)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_along_ps, sizeof sunbeams_along_ps,
            &g_res.along)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_shrink_ps, sizeof sunbeams_shrink_ps,
            &g_res.shrink)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_across_ps, sizeof sunbeams_across_ps,
            &g_res.across)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_down_ps, sizeof sunbeams_down_ps,
            &g_res.down)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g_device, &smooth, &g_res.smooth)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_color_ps, sizeof sunbeams_color_ps,
            &g_res.color)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, sunbeams_add_ps, sizeof sunbeams_add_ps, &g_res.add)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &adding, &g_res.adding)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &replacing, &g_res.replacing)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &look, nullptr, &g_res.look));
    if (!made) {
        wsmod_log("sunbeams: could not make the shaders or states: there are no beams");
        g_res.broken = true;
        wsmod_d3d11_fullscreen_release(&g_res.fullscreen);
        WSMOD_RELEASE_CLEAR(g_res.march);
        WSMOD_RELEASE_CLEAR(g_res.blur);
        WSMOD_RELEASE_CLEAR(g_res.along);
        WSMOD_RELEASE_CLEAR(g_res.shrink);
        WSMOD_RELEASE_CLEAR(g_res.across);
        WSMOD_RELEASE_CLEAR(g_res.down);
        WSMOD_RELEASE_CLEAR(g_res.smooth);
        WSMOD_RELEASE_CLEAR(g_res.color);
        WSMOD_RELEASE_CLEAR(g_res.add);
        WSMOD_RELEASE_CLEAR(g_res.adding);
        WSMOD_RELEASE_CLEAR(g_res.replacing);
        WSMOD_RELEASE_CLEAR(g_res.look);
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
    for (size_t i = 0; i < LIGHTS; i++) {
        WSMOD_RELEASE_CLEAR(g_res.lights[i]); // of the old size too
    }
    g_res.width = width;
    g_res.height = height;
    const UINT half_width = (width + 1) / 2;
    const UINT half_height = (height + 1) / 2;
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
        wsmod_log("sunbeams: could not make the %ux%u textures: there are no beams", width, height);
    }
    return made;
}

/// The size of the picture a lighting draw lights, if it lights all of it by the game's hardware depth.
///
/// @param c       The immediate context, at the draw.
/// @param width   Receives the width.
/// @param height  Receives the height.
/// @return False for any other draw: the water's (its depth is another texture), a portrait's (a corner of it).
static bool lights_the_picture(ID3D11DeviceContext* c, UINT* width, UINT* height) {
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11ShaderResourceView* map = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 3, 1, &depth);
    ID3D11DeviceContext_PSGetShaderResources(c, 9, 1, &map);
    D3D11_TEXTURE2D_DESC desc = {};
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)depth, &desc);
    bool whole = map && texture && (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0 && desc.SampleDesc.Count == 1;
    WSMOD_RELEASE(texture);
    WSMOD_RELEASE(depth);
    WSMOD_RELEASE(map);
    if (whole) {
        D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
        UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        ID3D11DeviceContext_RSGetViewports(c, &count, viewports);
        whole = count >= 1 && fabsf(viewports[0].Width - (float)desc.Width) <= 1 &&
            fabsf(viewports[0].Height - (float)desc.Height) <= 1;
    }
    *width = desc.Width;
    *height = desc.Height;
    return whole;
}

/// Draws one pass over all of a texture.
///
/// @param c       The immediate context, with the full-screen triangle bound.
/// @param shader  The pass's shader.
/// @param before  What it reads as t10. May be nullptr.
/// @param into    What it draws into.
static void draw_pass(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11ShaderResourceView* before,
                      const Drawn* into) {
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)into->view, &width, &height);
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
    ID3D11DeviceContext_RSSetViewports(c, 1, &viewport);
    wsmod_d3d11_set_targets(c, 1, &into->target, nullptr); // first: what it reads was the last pass's target
    ID3D11DeviceContext_PSSetShaderResources(c, BEFORE_SLOT, 1, &before);
    ID3D11DeviceContext_PSSetShader(c, shader, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(c);
}

/// Sends the look to the GPU if it has changed.
///
/// @param c  The immediate context.
static void send_look(ID3D11DeviceContext* c) {
    if (!g_look_sent) {
        ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_res.look, 0, nullptr, &g_look, 0, 0);
        g_look_sent = true;
    }
}

/// Along the lines of sight, the pattern averaged out, the soft copy, and the light at full size.
void wsmod_beam_passes_work_out(ID3D11DeviceContext* c, const float feet_m) {
    UINT width = 0;
    UINT height = 0;
    if (g_worked_out || !lights_the_picture(c, &width, &height) || !make_objects() || !have_textures(width, height)) {
        return;
    }
    const int timing = wsmod_gpu_timer_begin(g_timer, c);
    if (feet_m != g_look.feet_m) {
        g_look.feet_m = feet_m;
        g_look_sent = false;
    }
    send_look(c);
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(c, g_context1, &WORK_SLOTS, &saved);
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)width, .Height = (FLOAT)height, .MaxDepth = 1.0f};
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(c, &g_res.fullscreen, &viewport);
    ID3D11DeviceContext_OMSetBlendState(c, nullptr, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(c, LOOK_SLOT, 1, &g_res.look);
    ID3D11DeviceContext_PSSetSamplers(c, SMOOTH_SLOT, 1, &g_res.smooth);
    draw_pass(c, g_res.march, nullptr, &g_res.marched);
    draw_pass(c, g_res.blur, g_res.marched.view, &g_res.blurred);
    draw_pass(c, g_res.shrink, g_res.marched.view, &g_res.soft[0]);
    draw_pass(c, g_res.along, g_res.blurred.view, &g_res.marched); // what was in there has been read
    draw_pass(c, g_res.across, g_res.soft[0].view, &g_res.soft[1]);
    draw_pass(c, g_res.down, g_res.soft[1].view, &g_res.soft[0]);
    // the target first: Direct3D leaves a slot empty while its texture is one
    wsmod_d3d11_set_targets(c, 1, &g_res.beams.target, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, AROUND_SLOT, 1, &g_res.soft[0].view);
    draw_pass(c, g_res.color, g_res.marched.view, &g_res.beams);
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved);
    wsmod_gpu_timer_end(g_timer, c, timing);
    g_worked_out = true;
}

/// A view to draw into one of the game's light targets, kept from the last time if it can be.
///
/// @param light    The game's view to read it.
/// @param texture  The texture.
/// @return The view, or nullptr if it cannot be made. No reference is the caller's.
static ID3D11RenderTargetView* light_target(ID3D11ShaderResourceView* light, ID3D11Texture2D* texture) {
    for (size_t i = 0; i < LIGHTS; i++) {
        if (g_res.lights[i] && wsmod_d3d11_view_is_of((ID3D11View*)g_res.lights[i], texture)) {
            return g_res.lights[i];
        }
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC read;
    ID3D11ShaderResourceView_GetDesc(light, &read);
    const D3D11_RENDER_TARGET_VIEW_DESC desc = {
            .Format = read.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    ID3D11RenderTargetView* made = nullptr;
    if (FAILED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)texture, &desc, &made))) {
        return nullptr;
    }
    WSMOD_RELEASE(g_res.lights[LIGHTS - 1]);
    memmove(&g_res.lights[1], &g_res.lights[0], (LIGHTS - 1) * sizeof g_res.lights[0]);
    g_res.lights[0] = made;
    return made;
}

/// One pass into the light, the size of the beams.
void wsmod_beam_passes_add(ID3D11DeviceContext* c, ID3D11ShaderResourceView* light) {
    if (!g_worked_out || !light) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    const bool fits = texture && desc.Width == g_res.width && desc.Height == g_res.height &&
        desc.SampleDesc.Count == 1 && (desc.BindFlags & D3D11_BIND_RENDER_TARGET) != 0;
    ID3D11RenderTargetView* target = fits ? light_target(light, texture) : nullptr;
    WSMOD_RELEASE(texture);
    if (!target) {
        return;
    }
    g_worked_out = false; // once a frame
    const float noise = desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 0.0f : 1.0f / 255.0f;
    if (noise != g_look.noise) {
        g_look.noise = noise;
        g_look_sent = false;
        send_look(c);
    }
    const int timing = wsmod_gpu_timer_begin(g_timer, c);
    WSModD3D11PassState saved;
    WSModD3D11PassState saved_before;
    wsmod_d3d11_pass_state_save(c, g_context1, &ADD_SLOTS, &saved);
    wsmod_d3d11_pass_state_save(c, g_context1, &ADD_BEFORE_SLOTS, &saved_before);
    const D3D11_VIEWPORT viewport = {
            .Width = (FLOAT)g_res.width, .Height = (FLOAT)g_res.height, .MaxDepth = 1.0f,
        };
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(c, &g_res.fullscreen, &viewport);
    ID3D11DeviceContext_OMSetBlendState(c, g_look.only > 0 ? g_res.replacing : g_res.adding, no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetConstantBuffers(c, LOOK_SLOT, 1, &g_res.look);
    wsmod_d3d11_set_targets(c, 1, &target, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, BEFORE_SLOT, 1, &g_res.beams.view);
    ID3D11DeviceContext_PSSetShader(c, g_res.add, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(c);
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved_before);
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved); // last: the light can be read once it is no target
    wsmod_gpu_timer_end(g_timer, c, timing);
    if (!g_said) {
        g_said = true;
        wsmod_log("sunbeams: drawing beams into the light, %ux%u (format %d)", g_res.width, g_res.height,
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
void wsmod_beam_passes_frame_end(ID3D11DeviceContext* c) {
    g_worked_out = false;
    if (!g_timer) {
        return;
    }
    wsmod_gpu_timer_collect(g_timer, c, timed, nullptr);
    g_frames++;
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_log_ms) {
        if (g_next_log_ms != 0) {
            wsmod_log("sunbeams: %.3f ms of the GPU a frame (%u frames)", g_cost_ms / g_frames, g_frames);
        }
        g_next_log_ms = now_ms + LOG_INTERVAL_MS;
        g_cost_ms = 0;
        g_frames = 0;
    }
}

/// Sent with the next frame's passes.
void wsmod_beam_passes_set_look(const WSModBeamLook* look) {
    g_look = *look; // (the passes set noise and feet_m again where they need them)
    g_look_sent = false;
}

/// Keeps them.
void wsmod_beam_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, const bool log_cost) {
    g_device = device;
    g_context1 = context1;
    g_timer = log_cost ? wsmod_gpu_timer_create(device, TIMINGS, "sunbeams") : nullptr;
}
