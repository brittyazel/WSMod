// occlusion_passes.c - the passes' objects, and running them (see occlusion_passes.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_passes.h"

#include "assao.h"
#include "ssao_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

// how many of the pixel shader's texture slots are saved and put back around the passes; the game uses 8
#define SAVED_TEXTURES 8

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModOcclusionSettings g_settings;

/// Where LightSunSkyPS has what it multiplies a surface's color and its alpha by: the first number of cb0's fourth row.
static constexpr UINT SURFACE_SCALE_ROW = 3;
static constexpr UINT SURFACE_SCALE_BYTES = 16;

/// The objects of ours the passes use. Made at the first round, the texture again when the target size changes.
typedef struct {
    bool made;
    bool broken; // making something failed: the feature does nothing from then on
    WSModD3D11Fullscreen fullscreen; // the triangle, no-cull rasterizer, and no-depth states every pass draws with
    ID3D11PixelShader* apply;
    ID3D11PixelShader* direct;
    ID3D11Buffer* settings; // ssao.hlsl's Settings
    ID3D11Buffer* surfaces; // and its Surfaces: a row of the game's own
    ID3D11BlendState* opaque;
    ID3D11BlendState* multiply_alpha; // the G-buffer's alpha (ambient occlusion) times the occlusion
    ID3D11BlendState* replace_alpha; // the occlusion in that alpha's place
    ID3D11BlendState* darken; // the lit image's color times the source's alpha, plus the source's color
    UINT width; // the screen's size (the lit image's)
    UINT height;
    ID3D11RenderTargetView* finished_target; // the finished occlusion, at that size
    ID3D11ShaderResourceView* finished_view;
} Resources;

static Resources g_res;

// ---------------------------------------------------------------------------------------------------------------
// making our objects

/// Releases the finished occlusion's target and view, so they are made again at the next size.
static void release_texture() {
    WSMOD_RELEASE_CLEAR(g_res.finished_target);
    WSMOD_RELEASE_CLEAR(g_res.finished_view);
    g_res.width = 0;
    g_res.height = 0;
}

/// Makes the shaders, buffers, and states, once. They do not depend on the screen size.
///
/// @return false if the device would not make one of them.
static bool make_fixed_objects() {
    const float settings[4] = {g_settings.direct}; // Settings, in its order
    static_assert(sizeof settings % 16 == 0, "the settings are a constant buffer: a multiple of 16 bytes");
    const D3D11_BUFFER_DESC settings_desc = {
            .ByteWidth = sizeof settings, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA settings_data = {.pSysMem = settings};
    const D3D11_BUFFER_DESC surfaces_desc = {
            .ByteWidth = SURFACE_SCALE_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };

    D3D11_BLEND_DESC opaque = {};
    opaque.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // the G-buffer target's alpha times the occlusion; its color (the normal) is not written
    const D3D11_RENDER_TARGET_BLEND_DESC alpha_times_source = {
            .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_ONE,
            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA,
            .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA,
        };
    D3D11_BLEND_DESC multiply_alpha = opaque;
    multiply_alpha.RenderTarget[0] = alpha_times_source;
    D3D11_BLEND_DESC replace_alpha = opaque;
    replace_alpha.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
    // the lit image's color times the source's alpha (m), plus the source's color (before * (1 - m)); its alpha is
    // not written
    const D3D11_RENDER_TARGET_BLEND_DESC added_times_source = {
            .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_SRC_ALPHA,
            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE,
            .BlendOpAlpha = D3D11_BLEND_OP_ADD,
            .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
            D3D11_COLOR_WRITE_ENABLE_BLUE,
        };
    D3D11_BLEND_DESC darken = opaque;
    darken.RenderTarget[0] = added_times_source;

    return wsmod_d3d11_fullscreen_make(g_device, &g_res.fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, ssao_apply_ps, sizeof ssao_apply_ps, &g_res.apply)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, ssao_direct_ps, sizeof ssao_direct_ps,
            &g_res.direct)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &surfaces_desc, nullptr, &g_res.surfaces)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings_desc, &settings_data, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &opaque, &g_res.opaque)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &multiply_alpha, &g_res.multiply_alpha)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &replace_alpha, &g_res.replace_alpha)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &darken, &g_res.darken));
}

/// The fixed objects the first time, the texture and what ASSAO needs again when the size changes.
bool wsmod_occlusion_passes_ready(const UINT width, const UINT height, bool* remade) {
    if (g_res.broken) {
        return false;
    }
    if (!g_res.made) {
        g_res.made = true;
        if (!make_fixed_objects()) {
            wsmod_log("ssao: could not make its shaders or states; the picture stays as it was");
            g_res.broken = true;
            return false;
        }
    }
    if (g_res.width != width || g_res.height != height) {
        *remade = true;
        release_texture();
        if (!wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R8_UNORM, width, height, &g_res.finished_target,
                                    &g_res.finished_view) ||
            !wsmod_assao_make(g_device, width, height, g_settings.strength)) {
            wsmod_log("ssao: could not make its %ux%u textures; the picture stays as it was", width, height);
            release_texture();
            g_res.broken = true;
            return false;
        }
        g_res.width = width;
        g_res.height = height;
    }
    return true;
}

/// g_res.broken.
bool wsmod_occlusion_passes_broken() {
    return g_res.broken;
}

// ---------------------------------------------------------------------------------------------------------------
// the passes

/// The pixel-shader slots our passes bind their own objects in: b0-b1, t0-t7, and s0-s2.
static const WSModD3D11PassSlots PASS_SLOTS = {
        .constants = {.first = 0, .count = 2}, .textures = {.first = 0, .count = SAVED_TEXTURES},
        .samplers = {.first = 0, .count = 3},
    };

/// The last pass's blend state.
///
/// @param run  The run.
/// @return It.
static ID3D11BlendState* blend_for(const WSModOcclusionRun* run) {
    switch (run->use) {
    case WSMOD_OCCLUSION_INTO_ALPHA:
        // the game lights its plants with a shader that does not read the alpha, their fading out; ours does
        // (sky_variants), and with it in there what had almost faded out was left as a dark shape
        return run->plants ? g_res.replace_alpha : g_res.multiply_alpha;
    case WSMOD_OCCLUSION_OVER_ADDED_LIGHT:
        return g_res.darken;
    default:
        return g_res.opaque;
    }
}

/// ASSAO, if asked to work it out (the game's b0 is still bound then), then the last pass, with constants of its own.
void wsmod_occlusion_passes_run(ID3D11DeviceContext* context, const WSModOcclusionRun* run) {
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(context, g_context1, &PASS_SLOTS, &saved);

    constexpr ID3D11ShaderResourceView* const none[4] = {nullptr, nullptr, nullptr, nullptr};
    const bool over_added_light = run->use == WSMOD_OCCLUSION_OVER_ADDED_LIGHT;
    constexpr FLOAT no_factor[4] = {};
    // the game's views in t0-t3 are unbound first; each pass then binds its target without a depth target (which
    // unbinds the game's, so its depth can be read) before its inputs
    ID3D11DeviceContext_PSSetShaderResources(context, 0, 4, none);
    if (run->depth) {
        const WSModAssaoRun assao = {
                .depth = run->depth, .normals = run->normals, .plants = run->plants, .out = g_res.finished_target,
            };
        ID3D11DeviceContext_OMSetBlendState(context, g_res.opaque, no_factor, 0xffffffff);
        wsmod_assao_run(context, &g_res.fullscreen, &assao);
    }

    // the finished occlusion (t2) into its target, whose texture may be the normals'
    wsmod_d3d11_fullscreen_bind(context, &g_res.fullscreen, g_res.width, g_res.height);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &g_res.settings);
    wsmod_d3d11_set_targets(context, 1, &run->out, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(context, 2, 1, &g_res.finished_view);
    if (over_added_light) {
        ID3D11ShaderResourceView* const light[2] = {run->surfaces, run->before};
        ID3D11DeviceContext_PSSetShaderResources(context, 0, 2, light);
        ID3D11DeviceContext_PSSetConstantBuffers(context, 1, 1, &g_res.surfaces);
    }
    ID3D11DeviceContext_OMSetBlendState(context, blend_for(run), no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetShader(context, over_added_light ? g_res.direct : g_res.apply, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);

    ID3D11DeviceContext_PSSetShaderResources(context, 0, 4, none);
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved);
}

/// By a copy on the graphics card.
void wsmod_occlusion_passes_light(ID3D11DeviceContext* context) {
    (void)wsmod_d3d11_constants_copy(context, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 0, SURFACE_SCALE_ROW,
                                     g_res.surfaces, 0, SURFACE_SCALE_BYTES);
}

/// Keeps what it is given.
void wsmod_occlusion_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                        const WSModOcclusionSettings* settings) {
    g_device = device;
    g_context1 = context1;
    g_settings = *settings;
}
