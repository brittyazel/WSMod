// last_frame.c - see last_frame.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "last_frame.h"

#include "last_frame_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

#include <string.h>

/// How far away what has no depth is taken to be, in meters: the sky, and the land behind the view distance.
static constexpr float FAR_M = 1500.0f;

/// last_frame.hlsl's registers.
static constexpr WSModD3D11PassSlots SLOTS = {.constants = {0, 1}, .textures = {0, 4}, .samplers = {0, 1}};

/// last_frame.hlsl's cbuffer.
typedef struct {
    float rows[3][4];
    float size[2];
    float depth_of[2];
    float follows;
    float nearness_of_far;
    float past_white;
    float unused;
} Constants;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1;
static bool g_tried;
static bool g_made; ///< All that does not depend on the size.
static WSModD3D11Fullscreen g_fullscreen;
static ID3D11PixelShader* g_shader;
static ID3D11SamplerState* g_sampler;
static ID3D11Buffer* g_constants;

/// The last frame and this one, by turns.
static struct {
    UINT width; ///< 0: there are none.
    UINT height;
    bool failed;
    ID3D11RenderTargetView* targets[2];
    ID3D11ShaderResourceView* views[2];
    size_t newest;
    bool filled; ///< The newest has a frame.
    bool past_white; ///< They are of a picture that goes past white.
} g_frames;

/// Keeps both; the rest is made at the first frame.
void wsmod_last_frame_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1) {
    g_device = device;
    g_context1 = context1;
}

/// Makes the shader and what it needs, the first time.
///
/// @return False if something could not be made, now or then (logged once).
static bool make_objects() {
    if (g_tried) {
        return g_made;
    }
    g_tried = true;
    const D3D11_SAMPLER_DESC sampler = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    static_assert(sizeof(Constants) % 16 == 0);
    const D3D11_BUFFER_DESC constants = {
            .ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    g_made = wsmod_d3d11_fullscreen_make(g_device, &g_fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, cmaa2_last_frame_ps, sizeof cmaa2_last_frame_ps,
            &g_shader)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g_device, &sampler, &g_sampler)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &constants, nullptr, &g_constants));
    if (!g_made) {
        wsmod_log("cmaa2: could not make what the last frame is mixed in with: each frame stays by itself");
    }
    return g_made;
}

/// Makes the two frames, if there are none of this size.
///
/// @param width   In pixels.
/// @param height  The same.
/// @param past_white  The picture goes past white.
/// @return False if they could not be made (logged once for each size).
static bool make_frames(const UINT width, const UINT height, const bool past_white) {
    if (g_frames.width == width && g_frames.height == height && g_frames.past_white == past_white) {
        return !g_frames.failed;
    }
    for (size_t i = 0; i < 2; i++) {
        WSMOD_RELEASE_CLEAR(g_frames.targets[i]);
        WSMOD_RELEASE_CLEAR(g_frames.views[i]);
    }
    memset(&g_frames, 0, sizeof g_frames);
    g_frames.width = width;
    g_frames.height = height;
    g_frames.past_white = past_white;
    // two bits a color more than the picture has: mixing rounds in every frame. Folded, far brighter colors lie a step
    // apart: there it is as fine as it can be
    const DXGI_FORMAT format = past_white ? DXGI_FORMAT_R16G16B16A16_UNORM : DXGI_FORMAT_R10G10B10A2_UNORM;
    for (size_t i = 0; i < 2 && !g_frames.failed; i++) {
        g_frames.failed = !wsmod_d3d11_make_drawn(g_device, format, width, height,
                                                  &g_frames.targets[i], &g_frames.views[i]);
    }
    if (g_frames.failed) {
        wsmod_log("cmaa2: no room to keep the last frame (%ux%u): each stays by itself", width, height);
    }
    return !g_frames.failed;
}

/// Into the older of the two, from the newer.
ID3D11ShaderResourceView* wsmod_last_frame_mix(ID3D11DeviceContext* context, const WSModFrameMix* mix) {
    if (!g_device || !make_objects() || !make_frames(mix->width, mix->height, mix->past_white)) {
        return nullptr;
    }
    Constants constants = {
            .size = {(float)mix->width, (float)mix->height}, .depth_of = {mix->depth_of[0], mix->depth_of[1]},
            .follows = mix->follows && g_frames.filled ? 1.0f : 0.0f, .nearness_of_far = 1.0f / FAR_M,
            .past_white = mix->past_white ? 1.0f : 0.0f,
        };
    memcpy(constants.rows, mix->rows, sizeof constants.rows);
    const size_t next = 1 - g_frames.newest;
    ID3D11ShaderResourceView* const textures[4] = {mix->picture, g_frames.views[g_frames.newest], mix->depth, mix->drawn};

    WSModD3D11PassState state;
    wsmod_d3d11_pass_state_save(context, g_context1, &SLOTS, &state);
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_constants, 0, nullptr, &constants, 0, 0);
    wsmod_d3d11_fullscreen_bind(context, &g_fullscreen, mix->width, mix->height);
    ID3D11DeviceContext_OMSetBlendState(context, nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
    wsmod_d3d11_set_targets(context, 1, &g_frames.targets[next], nullptr); // the world's depth is no target any more
    ID3D11DeviceContext_PSSetShaderResources(context, 0, 4, textures);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &g_constants);
    ID3D11DeviceContext_PSSetSamplers(context, 0, 1, &g_sampler);
    ID3D11DeviceContext_PSSetShader(context, g_shader, nullptr, 0);
    wsmod_d3d11_fullscreen_draw(context);
    wsmod_d3d11_pass_state_restore(context, g_context1, &state);

    g_frames.newest = next;
    g_frames.filled = true;
    return g_frames.views[next];
}
