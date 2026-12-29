// lighting_gbuffer.c - the copy, and the listener that follows the game's texture (see lighting_gbuffer.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting_gbuffer.h"

#include "hooks.h"
#include "textures.h"

#include "../com.h"
#include "../log.h"
#include "../../utils/copy_age.h"

/// The pixel shader's slot the lighting reads it in.
static constexpr UINT SLOT = 2;

static ID3D11Device* g_device;
static WSModLightingGbufferPutAgain* g_put_again;

static struct {
    ID3D11Resource* game; ///< The game's texture, with a reference.
    ID3D11Texture2D* copy;
    ID3D11RenderTargetView* target;
    ID3D11ShaderResourceView* view; ///< nullptr: the game's cannot be copied.
    UINT width;
    UINT height;
    WSModCopyAge age;
} g_gbuffer;

/// The game's t2 while the draw has the copy, with a reference; nullptr: the draw has the game's.
static ID3D11ShaderResourceView* g_swapped;
static bool g_said_no_copy;

/// Makes the copy's texture for a texture of the game's, in place of the one for another.
///
/// @param game  The game's texture; this takes over the caller's reference.
/// @param view  The game's view of it.
static void make_for(ID3D11Resource* game, ID3D11ShaderResourceView* view) {
    WSMOD_RELEASE_CLEAR(g_gbuffer.game);
    WSMOD_RELEASE_CLEAR(g_gbuffer.copy);
    WSMOD_RELEASE_CLEAR(g_gbuffer.target);
    WSMOD_RELEASE_CLEAR(g_gbuffer.view);
    g_gbuffer.game = game;
    // (not known whether the game has it bound: it cannot be, as it is read)
    wsmod_copy_age_bound(&g_gbuffer.age, false);
    wsmod_copy_age_frame_end(&g_gbuffer.age);
    g_gbuffer.age.changes++; // another texture: nothing worked out from the last one holds
    D3D11_TEXTURE2D_DESC desc;
    if (!wsmod_d3d11_texture_desc(game, &desc)) {
        return;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc;
    ID3D11ShaderResourceView_GetDesc(view, &view_desc);
    const D3D11_TEXTURE2D_DESC copy = wsmod_d3d11_texture_like(&desc,
                                                               D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    const D3D11_RENDER_TARGET_VIEW_DESC target = {
            .Format = view_desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    const bool plain = desc.SampleDesc.Count == 1 && desc.ArraySize == 1 &&
        view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D;
    const bool made = plain &&
        SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &copy, nullptr, &g_gbuffer.copy)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_gbuffer.copy, &target,
            &g_gbuffer.target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_gbuffer.copy, &view_desc,
            &g_gbuffer.view));
    if (!made) {
        WSMOD_RELEASE_CLEAR(g_gbuffer.view);
        if (!g_said_no_copy) {
            g_said_no_copy = true;
            wsmod_log("d3d11/lighting_gbuffer: could not copy the G-buffer texture (%ux%u, format %u, view format %u): "
                      "no ambient occlusion, and the game's own shadows", desc.Width, desc.Height,
                      (unsigned)desc.Format, (unsigned)view_desc.Format);
        }
        return;
    }
    g_gbuffer.width = desc.Width;
    g_gbuffer.height = desc.Height;
}

/// Copies the game's texture.
///
/// @param context  The immediate context.
/// @param gbuffer  Its version and changes are set.
static void copy_again(ID3D11DeviceContext* context, WSModLightingGbuffer* gbuffer) {
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource*)g_gbuffer.copy, g_gbuffer.game);
    wsmod_copy_age_made(&g_gbuffer.age);
    gbuffer->version = g_gbuffer.age.version;
    gbuffer->changes = g_gbuffer.age.changes;
}

/// The game's t2, or what it was before the copy took its place at this draw.
bool wsmod_lighting_gbuffer_open(ID3D11DeviceContext* context, WSModLightingGbuffer* gbuffer) {
    ID3D11ShaderResourceView* view = g_swapped;
    if (!view) {
        ID3D11DeviceContext_PSGetShaderResources(context, SLOT, 1, &view);
        if (!view) {
            return false;
        }
        ID3D11ShaderResourceView_Release(view); // the context keeps it
    }
    if (!wsmod_d3d11_view_is_of((ID3D11View*)view, g_gbuffer.game)) {
        ID3D11Resource* game = nullptr;
        ID3D11ShaderResourceView_GetResource(view, &game);
        make_for(game, view);
    }
    if (!g_gbuffer.view) {
        return false;
    }
    const WSModLightingGbuffer now = {
            .game = view, .copy = g_gbuffer.target, .width = g_gbuffer.width, .height = g_gbuffer.height,
            .version = g_gbuffer.age.version, .changes = g_gbuffer.age.changes,
        };
    *gbuffer = now;
    if (!wsmod_copy_age_holds(&g_gbuffer.age)) {
        copy_again(context, gbuffer);
    }
    return true;
}

/// The copy, then the first feature's part.
void wsmod_lighting_gbuffer_renew(ID3D11DeviceContext* context, const bool put_again, WSModLightingGbuffer* gbuffer) {
    copy_again(context, gbuffer);
    if (put_again && g_put_again) {
        g_put_again(context, gbuffer);
    }
}

/// Keeps the game's view the first time at a draw.
void wsmod_lighting_gbuffer_bind(ID3D11DeviceContext* context) {
    if (!g_swapped) {
        ID3D11DeviceContext_PSGetShaderResources(context, SLOT, 1, &g_swapped); // with a reference
    }
    ID3D11DeviceContext_PSSetShaderResources(context, SLOT, 1, &g_gbuffer.view);
}

/// Keeps the device.
///
/// @param device     The game's device.
/// @param immediate  Unused.
static void device_made(ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    g_device = device;
}

/// When the game sets render targets: whether its texture is one of them.
///
/// @param context  Unused.
/// @param count    How many, or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL (nothing changes).
/// @param targets  The targets.
/// @param depth    Unused.
static void before_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                               ID3D11RenderTargetView* const* targets,
                               [[maybe_unused]] ID3D11DepthStencilView* depth) {
    if (count != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) {
        wsmod_copy_age_bound(&g_gbuffer.age, wsmod_d3d11_targets_include(targets, count, g_gbuffer.game));
    }
}

/// Before each of the game's draws: it changes the texture if that is bound.
///
/// @param context  Unused.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    wsmod_copy_age_drawn(&g_gbuffer.age);
    return nullptr;
}

/// After each: the game's t2 back, if the draw had the copy.
///
/// @param context  The immediate context.
static void after_draw(ID3D11DeviceContext* context) {
    if (g_swapped) {
        ID3D11DeviceContext_PSSetShaderResources(context, SLOT, 1, &g_swapped);
        WSMOD_RELEASE_CLEAR(g_swapped);
    }
}

/// After the game's draws recorded on other threads were played back (parallel_draws): as a draw.
///
/// @param context  Unused.
static void after_played_back([[maybe_unused]] ID3D11DeviceContext* context) {
    wsmod_copy_age_drawn(&g_gbuffer.age);
}

/// At the end of each frame.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_copy_age_frame_end(&g_gbuffer.age);
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .before_set_targets = before_set_targets, .before_draw = before_draw,
        .after_draw = after_draw, .after_played_back = after_played_back, .before_present = before_present,
    };

/// Listens, once.
bool wsmod_lighting_gbuffer_install() {
    static bool tried;
    static bool listening;
    if (!tried) {
        tried = true;
        listening = wsmod_d3d11_listen("lighting_gbuffer", &LISTENER);
    }
    return listening;
}

/// Keeps it.
void wsmod_lighting_gbuffer_first(WSModLightingGbufferPutAgain* put_again) {
    g_put_again = put_again;
}
