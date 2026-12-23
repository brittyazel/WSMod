// occlusion_passes.c - the passes' objects, and running them (see occlusion_passes.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_passes.h"

#include "assao.h"
#include "ssao_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/log.h"

// how many of the pixel shader's texture slots are saved and put back around the passes; the game uses 8
#define SAVED_TEXTURES 8

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModOcclusionSettings g_settings;
static bool g_running;

/// The objects of ours the passes use. Made at the first round, the texture again when the target size changes.
typedef struct {
    bool made;
    bool broken; // making something failed: the feature does nothing from then on
    WSModD3D11Fullscreen fullscreen; // the triangle, no-cull rasterizer and no-depth states every pass draws with
    ID3D11PixelShader* apply;
    ID3D11PixelShader* direct;
    ID3D11Buffer* settings; // ssao.hlsl's Settings
    ID3D11Buffer* sky_only; // the same with direct 0: for a round whose lit image could not be copied
    ID3D11BlendState* opaque;
    ID3D11BlendState* multiply_alpha; // the G-buffer's alpha (ambient occlusion) times the occlusion
    ID3D11BlendState* replace_alpha; // the occlusion in that alpha's place
    ID3D11BlendState* darken; // the lit image's colour times the source's alpha, plus the source's colour
    UINT width; // the screen's size (the lit image's)
    UINT height;
    ID3D11RenderTargetView* finished_target; // the finished occlusion, at that size
    ID3D11ShaderResourceView* finished_view;
} Resources;

static Resources g_res;

// ---------------------------------------------------------------------------------------------------------------
// making our objects

/// Makes the texture of the finished occlusion, with a target and a view on it, which keep it.
///
/// @param width   Its width in pixels.
/// @param height  Its height in pixels.
/// @return false if the device would not make one of the three; what was made is left for release_texture.
static bool make_texture(const UINT width, const UINT height) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &texture))) {
        return false;
    }
    const bool made = SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)texture, nullptr,
            &g_res.finished_target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)texture, nullptr,
            &g_res.finished_view));
    ID3D11Texture2D_Release(texture);
    return made;
}

/// Releases its target and view, so they are made again at the next size.
static void release_texture() {
    WSMOD_RELEASE_CLEAR(g_res.finished_target);
    WSMOD_RELEASE_CLEAR(g_res.finished_view);
    g_res.width = 0;
    g_res.height = 0;
}

/// Makes the shaders, buffers and states, once. They do not depend on the screen size.
///
/// @return false if the device would not make one of them.
static bool make_fixed_objects() {
    const float settings[4] = {g_settings.direct}; // Settings, in its order
    constexpr float sky_only[4] = {};
    static_assert(sizeof settings % 16 == 0, "the settings are a constant buffer: a multiple of 16 bytes");
    const D3D11_BUFFER_DESC settings_desc = {
            .ByteWidth = sizeof settings, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA settings_data = {.pSysMem = settings};
    const D3D11_SUBRESOURCE_DATA sky_only_data = {.pSysMem = sky_only};

    D3D11_BLEND_DESC opaque = {};
    opaque.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // the G-buffer target's alpha times the occlusion; its colour (the normal) is not written
    const D3D11_RENDER_TARGET_BLEND_DESC alpha_times_source = {
            .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_ONE,
            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA,
            .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA,
        };
    D3D11_BLEND_DESC multiply_alpha = opaque;
    multiply_alpha.RenderTarget[0] = alpha_times_source;
    D3D11_BLEND_DESC replace_alpha = opaque;
    replace_alpha.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
    // the lit image's colour times the source's alpha (m), plus the source's colour (before * (1 - m)); its alpha is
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
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings_desc, &settings_data, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings_desc, &sky_only_data, &g_res.sky_only)) &&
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
        if (!make_texture(width, height) || !wsmod_assao_make(g_device, width, height, g_settings.strength)) {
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

/// The pixel-shader slots our passes bind their own objects in: b0-b1, t0-t7 and s0-s2.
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

/// ASSAO, if asked to work it out, then the last pass.
void wsmod_occlusion_passes_run(ID3D11DeviceContext* c, const WSModOcclusionRun* run) {
    g_running = true;
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(c, g_context1, &PASS_SLOTS, &saved);

    constexpr ID3D11ShaderResourceView* const none[4] = {nullptr, nullptr, nullptr, nullptr};
    const bool over_added_light = run->use == WSMOD_OCCLUSION_OVER_ADDED_LIGHT;
    constexpr FLOAT no_factor[4] = {};
    // the game's views in t0-t3 are unbound first; each pass then binds its target without a depth target (which
    // unbinds the game's, so its depth can be read) before its inputs
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, none);
    if (run->depth) {
        const WSModAssaoRun assao = {
                .camera = run->camera, .depth = run->depth, .normals = run->normals, .plants = run->plants,
                .out = g_res.finished_target,
            };
        ID3D11DeviceContext_OMSetBlendState(c, g_res.opaque, no_factor, 0xffffffff);
        wsmod_assao_run(c, &g_res.fullscreen, &assao);
    }

    // the finished occlusion (t2) into its target, whose texture may be the normals'
    const D3D11_VIEWPORT viewport = {
            .Width = (FLOAT)g_res.width, .Height = (FLOAT)g_res.height, .MaxDepth = 1.0f,
        };
    wsmod_d3d11_fullscreen_bind(c, &g_res.fullscreen, &viewport);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, run->sky_only ? &g_res.sky_only : &g_res.settings);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &run->out, nullptr);
    ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.finished_view);
    if (over_added_light) {
        ID3D11DeviceContext_PSSetShaderResources(c, 1, 1, &run->before);
    }
    ID3D11DeviceContext_OMSetBlendState(c, blend_for(run), no_factor, 0xffffffff);
    ID3D11DeviceContext_PSSetShader(c, over_added_light ? g_res.direct : g_res.apply, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(c);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, none);
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved);
    g_running = false;
}

/// g_running.
bool wsmod_occlusion_passes_running() {
    return g_running;
}

/// Keeps what it is given.
void wsmod_occlusion_passes_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                        const WSModOcclusionSettings* settings) {
    g_device = device;
    g_context1 = context1;
    g_settings = *settings;
}
