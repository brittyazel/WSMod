// cmaa2.c - finding the game's FXAA draw and taking it (see cmaa2.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmaa2.h"

#include "cmaa2_passes.h"
#include "fxaa_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/log.h"

#include <stdint.h>

/// Noted on each of the game's FXAA shaders.
static constexpr GUID FXAA_GUID = {
        .Data1 = 0x3e7a90b2, .Data2 = 0x41cd, .Data3 = 0x4f0b, .Data4 = {0x9e, 0x62, 0x1a, 0x5d, 0xc7, 0x08, 0xb3, 0x94}
    };
/// The vertices of the game's draw of a whole picture.
static constexpr UINT PICTURE_VERTICES = 4;

#define OFF_SWITCH_PATH "wsmod\\cmaa2_off"

static WSModFileSwitch g_off_switch;
static ID3D11DeviceContext* g_context; ///< The game's immediate context; nullptr without a device.
static WSModD3D11MarkCache g_fxaa_cache; // only touched on the thread that renders
static UINT g_screen_width; ///< Of the last frame shown.
static UINT g_screen_height;
static bool g_bound; ///< The draw being made shows CMAA2's result: after_draw puts back what that took.

/// When the game makes a pixel shader: notes on it whether it is FXAA.
///
/// @param device    Unused.
/// @param bytecode  Its bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (wsmod_cmaa2_is_fxaa(bytecode, size)) {
        static constexpr uint32_t YES = 1;
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &FXAA_GUID, &YES, sizeof YES);
    }
}

/// The picture the game's FXAA draw reads, if it is the screen's: as large as the screen and as what is drawn into.
///
/// @param c  The immediate context.
/// @return The picture, with a reference for the caller; nullptr if the draw is left alone.
static ID3D11ShaderResourceView* screens_picture(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* picture = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 1, &picture);
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &target, nullptr);
    UINT width;
    UINT height;
    UINT target_width;
    UINT target_height;
    wsmod_d3d11_view_size((ID3D11View*)picture, &width, &height);
    wsmod_d3d11_view_size((ID3D11View*)target, &target_width, &target_height);
    WSMOD_RELEASE(target);
    if (width == 0 || width != g_screen_width || height != g_screen_height || width != target_width ||
        height != target_height) {
        WSMOD_RELEASE_CLEAR(picture);
    }
    return picture;
}

/// Before each of the game's draws: at the FXAA of the screen, CMAA2, and the shader that shows its result.
///
/// @param c  The immediate context.
/// @return That shader for that draw; nullptr to keep the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    const WSModD3D11Draw* draw = wsmod_d3d11_current_draw();
    uint32_t is_fxaa;
    if (g_off_switch.on || draw->kind != WSMOD_D3D11_DRAW_INSTANCED || draw->count != PICTURE_VERTICES ||
        !wsmod_d3d11_mark_drawn(&g_fxaa_cache, c, &FXAA_GUID, &is_fxaa, sizeof is_fxaa)) {
        return nullptr;
    }
    ID3D11ShaderResourceView* picture = screens_picture(c);
    if (!picture) {
        return nullptr;
    }
    const bool worked_out = wsmod_cmaa2_passes_work_out(c, picture, g_screen_width, g_screen_height);
    WSMOD_RELEASE(picture);
    if (!worked_out) {
        return nullptr;
    }
    g_bound = true;
    return wsmod_cmaa2_passes_bind(c);
}

/// After that draw: puts back what before_draw bound.
///
/// @param c  The immediate context.
static void after_draw(ID3D11DeviceContext* c) {
    if (g_bound) {
        g_bound = false;
        wsmod_cmaa2_passes_unbind(c);
    }
}

/// At the end of each frame: the screen's size, and the off switch.
///
/// @param swap_chain  The swap chain shown.
static void before_present(IDXGISwapChain* swap_chain) {
    if (!g_context) {
        return;
    }
    DXGI_SWAP_CHAIN_DESC desc;
    if (SUCCEEDED(IDXGISwapChain_GetDesc(swap_chain, &desc))) {
        g_screen_width = desc.BufferDesc.Width;
        g_screen_height = desc.BufferDesc.Height;
    }
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("cmaa2: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there): the game's FXAA" : "back on");
    }
}

/// When the game makes its device: kept for the passes.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    wsmod_cmaa2_passes_device_made(device, wsmod_d3d11_context1(immediate));
}

/// When the game replaces its device: the old one is not used again.
static void device_lost() {
    g_context = nullptr;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .after_draw = after_draw, .before_present = before_present,
    };

/// Asks to be told about the game's device.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH); // else: never off
    if (wsmod_d3d11_listen("cmaa2", &LISTENER)) {
        wsmod_log("cmaa2: on: it takes the place of the game's FXAA, where that is on");
    }
}

const WSModFeature wsmod_cmaa2_feature = {
        .name = "cmaa2",
        .enabled_by_default = true,
        .description =
        "# On by default. Smooths jagged edges with Intel's CMAA2 in place of the game's FXAA, in the same time. FXAA\n"
        "# also softens textures and small things, and does not see edges between colours that are equally bright.\n"
        "# Keep FXAA on in the game's settings: CMAA2 takes its place, and its level then makes no difference.\n"
        "# While the game runs, creating the file wsmod\\cmaa2_off in the game folder brings FXAA back, to compare\n"
        "# (deleting it turns CMAA2 on again).\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
