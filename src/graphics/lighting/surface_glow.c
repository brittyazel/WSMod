// surface_glow.c - see surface_glow.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "surface_glow.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/lighting_draw.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/lighting_shaders.h"
#include "../../platform/game/picture_size.h"
#include "../../platform/log.h"

static constexpr GUID SUN_GUID = {
        .Data1 = 0x7c1e5a90, .Data2 = 0x3b42, .Data3 = 0x4d17, .Data4 = {0x9a, 0x0e, 0x55, 0x21, 0xc8, 0x6f, 0x13, 0xbe}
    };
static constexpr UINT GLOW_SLOT = 12;

static WSModD3D11MarkCache g_cache;
static WSModFileSwitch g_view;
static bool g_view_known;
static UINT g_screen_width; ///< Of the last frame shown.
static UINT g_screen_height;
static bool g_wanted; ///< The next copy is of use.
static bool g_taken; ///< It is, of this frame.
static bool g_cleared; ///< The surfaces were, at the end of the last: there are no old ones.
static bool g_failed; ///< Something could not be made: it is not tried again.
static ID3D11Texture2D* g_copy;
static ID3D11ShaderResourceView* g_copy_view;
static ID3D11RenderTargetView* g_surfaces; ///< The game's picture, to clear it.

/// Notes LightSunSkyPS.
void wsmod_surface_glow_shader_made(const void* bytecode, const SIZE_T size, ID3D11PixelShader* shader) {
    const WSModLightingRole role = wsmod_lighting_shader(bytecode, size).role;
    if (role == WSMOD_LIGHTING_SUN || role == WSMOD_LIGHTING_SUN_DEPTH) {
        static constexpr uint32_t YES = 1;
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SUN_GUID, &YES, sizeof YES);
    }
}

/// The first of each frame that is the world's. A portrait's is not: one can be lit on the world's own pictures right
/// before it, in a small corner of them.
void wsmod_surface_glow_drawn(ID3D11DeviceContext* context) {
    if (g_taken || !g_wanted || g_failed) {
        return;
    }
    uint32_t is_sun;
    if (!wsmod_d3d11_mark_drawn(&g_cache, context, &SUN_GUID, &is_sun, sizeof is_sun)) {
        return;
    }
    ID3D11ShaderResourceView* surfaces = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &surfaces);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)surfaces, &desc);
    if (texture && wsmod_picture_is_screens(desc.Width, desc.Height, g_screen_width, g_screen_height) &&
        wsmod_lighting_draw_covers(context, desc.Width, desc.Height)) {
        if (!wsmod_d3d11_view_is_of((ID3D11View*)g_surfaces, texture)) {
            WSMOD_RELEASE_CLEAR(g_surfaces);
            WSMOD_RELEASE_CLEAR(g_copy_view);
            WSMOD_RELEASE_CLEAR(g_copy);
            const D3D11_TEXTURE2D_DESC ours = wsmod_d3d11_texture_like(&desc, D3D11_BIND_SHADER_RESOURCE);
            ID3D11Device* device = nullptr;
            ID3D11DeviceContext_GetDevice(context, &device);
            D3D11_SHADER_RESOURCE_VIEW_DESC view;
            ID3D11ShaderResourceView_GetDesc(surfaces, &view);
            HRESULT hr = wsmod_d3d11_create_texture_2d(device, &ours, nullptr, &g_copy);
            if (SUCCEEDED(hr)) {
                hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)g_copy, &view, &g_copy_view);
            }
            if (SUCCEEDED(hr)) {
                hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource*)texture, nullptr, &g_surfaces);
            }
            const bool made = SUCCEEDED(hr);
            WSMOD_RELEASE(device);
            g_failed = !made;
            wsmod_log("lighting: what glows by itself %s (%ux%u)",
                      made ? "has halos, and is brighter in HDR" : "cannot be told: no copy of the surfaces",
                      desc.Width, desc.Height);
        }
        if (!g_failed) {
            ID3D11DeviceContext_CopyResource(context, (ID3D11Resource*)g_copy, (ID3D11Resource*)texture);
            g_taken = true;
        }
    }
    WSMOD_RELEASE(texture);
    WSMOD_RELEASE(surfaces);
}

/// Only what has no old surfaces in it.
WSModGlowUse wsmod_surface_glow_bind(ID3D11DeviceContext* context) {
    if (!g_taken || !g_cleared) {
        return WSMOD_GLOW_NONE;
    }
    ID3D11DeviceContext_PSSetShaderResources(context, GLOW_SLOT, 1, &g_copy_view);
    return g_view.on ? WSMOD_GLOW_ALONE : WSMOD_GLOW_RAISED;
}

/// Looks for the switch too.
void wsmod_surface_glow_frame_end(ID3D11DeviceContext* context, const UINT screen_width, const UINT screen_height,
                                  const bool wanted) {
    g_screen_width = screen_width;
    g_screen_height = screen_height;
    if (!g_view_known) {
        g_view_known = true;
        (void)wsmod_file_switch_init(&g_view, "wsmod\\glow_view");
    }
    (void)wsmod_file_switch_follow(&g_view, GetTickCount64(),
                                   "lighting: only what glows is shown (wsmod\\glow_view is there)",
                                   "lighting: the whole picture is shown again");
    g_taken = false;
    g_wanted = wanted || g_view.on;
    g_cleared = g_wanted && g_surfaces;
    if (g_cleared) {
        static constexpr FLOAT NOTHING[4] = {};
        ID3D11DeviceContext_ClearRenderTargetView(context, g_surfaces, NOTHING);
    }
}

/// Made anew for the next.
void wsmod_surface_glow_device_lost() {
    WSMOD_RELEASE_CLEAR(g_surfaces);
    WSMOD_RELEASE_CLEAR(g_copy_view);
    WSMOD_RELEASE_CLEAR(g_copy);
    g_taken = false;
    g_wanted = false;
    g_cleared = false;
    g_failed = false;
}

/// Nothing of the game's is in that slot.
void wsmod_surface_glow_unbind(ID3D11DeviceContext* context) {
    ID3D11ShaderResourceView* const none = nullptr;
    ID3D11DeviceContext_PSSetShaderResources(context, GLOW_SLOT, 1, &none);
}
