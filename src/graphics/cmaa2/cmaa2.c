// cmaa2.c - finding the game's FXAA draw and taking it (see cmaa2.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmaa2.h"

#include "cmaa2_passes.h"
#include "fxaa_shaders.h"
#include "last_frame.h"
#include "view_motion.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/picture_range.h"
#include "../../platform/game/picture_size.h"
#include "../../platform/game/render_stage.h"
#include "../../platform/game/world.h"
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
static ID3D11ShaderResourceView* g_depth; ///< The world's,
static UINT g_depth_size[2]; ///< and how large it is.
static WSModSeen g_seen; ///< How this frame sees the world,
static bool g_seen_now; ///< once that is known;
static bool g_kept_now; ///< and it was mixed, and is kept for the next.
static WSModSeen g_seen_last; ///< How the last frame did,
static bool g_kept_last; ///< if that was kept.
static float g_brightest = 1.0f; ///< How far past white the picture goes: what is kept of one is folded for that.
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

/// The picture the game's FXAA draw reads, if it is the screen's (game/picture_size) and as large as what is drawn into.
///
/// @param context  The immediate context.
/// @param size     Receives its width and height.
/// @param steps    Receives how many steps a color has in what is drawn into, if that is 8 bits; 0: more.
/// @return The picture, with a reference for the caller; nullptr if the draw is left alone.
static ID3D11ShaderResourceView* screens_picture(ID3D11DeviceContext* context, UINT size[2], UINT* steps) {
    ID3D11ShaderResourceView* picture = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &picture);
    ID3D11DeviceContext_OMGetRenderTargets(context, 1, &target, nullptr);
    wsmod_d3d11_view_size((ID3D11View*)picture, &size[0], &size[1]);
    D3D11_TEXTURE2D_DESC into = {};
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)target, &into);
    WSMOD_RELEASE(texture);
    const bool eight_bits = into.Format == DXGI_FORMAT_R8G8B8A8_UNORM || into.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
    *steps = eight_bits ? 255 : 0;
    WSMOD_RELEASE(target);
    if (!wsmod_picture_is_screens(size[0], size[1], g_screen_width, g_screen_height) || size[0] != into.Width ||
        size[1] != into.Height) {
        WSMOD_RELEASE_CLEAR(picture);
    }
    return picture;
}

/// Once the world is lit, when the view is set and its depth is bound: notes both for the end of the frame.
static void world_lit() {
    const uint8_t* scene = wsmod_world_scene();
    if (!g_context || !scene || g_off_switch.on) {
        return;
    }
    ID3D11DepthStencilView* target = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(g_context, 0, nullptr, &target);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* depth = wsmod_d3d11_view_texture((ID3D11View*)target, &desc);
    if (depth && wsmod_picture_is_screens(desc.Width, desc.Height, g_screen_width, g_screen_height)) {
        if (!wsmod_d3d11_view_is_of((ID3D11View*)g_depth, depth)) {
            WSMOD_RELEASE_CLEAR(g_depth);
            const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
                    .Format = wsmod_d3d11_depth_view_format(desc.Format),
                    .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D.MipLevels = 1,
                };
            ID3D11Device* device = nullptr;
            ID3D11DeviceContext_GetDevice(g_context, &device);
            const bool made = view.Format != DXGI_FORMAT_UNKNOWN &&
                SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)depth, &view, &g_depth));
            wsmod_log("cmaa2: %s", made
                                       ? "the last frame is followed by the world's depth"
                                       : "the world's depth cannot be read: each frame stays by itself");
            WSMOD_RELEASE(device);
        }
        g_seen = wsmod_seen_from(scene);
        g_seen_now = true;
        g_depth_size[0] = desc.Width;
        g_depth_size[1] = desc.Height;
    }
    WSMOD_RELEASE(depth);
    WSMOD_RELEASE(target);
}

/// Mixes the smoothed picture with the last frame.
///
/// @param context  The immediate context.
/// @param drawn    The picture as the game drew it.
/// @param size     The picture's width and height.
/// @return What came of it; nullptr if the depth is not known, or something could not be made.
static ID3D11ShaderResourceView* mixed_with_last(ID3D11DeviceContext* context, ID3D11ShaderResourceView* drawn,
                                                 const UINT size[2]) {
    if (!g_seen_now || !g_depth || g_depth_size[0] != size[0] || g_depth_size[1] != size[1]) {
        return nullptr;
    }
    WSModFrameMix mix = {
            .picture = wsmod_cmaa2_passes_result(), .drawn = drawn, .depth = g_depth, .past_white = g_brightest > 1.0f,
            .depth_of = {g_seen.depth[0], g_seen.depth[1]},
            .width = size[0], .height = size[1],
        };
    mix.follows = g_kept_last && wsmod_view_motion(&g_seen, &g_seen_last, mix.rows);
    ID3D11ShaderResourceView* mixed = wsmod_last_frame_mix(context, &mix);
    g_seen_last = g_seen;
    g_kept_now = mixed != nullptr;
    return mixed;
}

/// Before each of the game's draws: at the FXAA of the screen, CMAA2, and the shader that shows its result.
///
/// @param context  The immediate context.
/// @return That shader for that draw; nullptr to keep the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    const WSModD3D11Draw* draw = wsmod_d3d11_current_draw();
    uint32_t is_fxaa;
    if (g_off_switch.on || draw->kind != WSMOD_D3D11_DRAW_INSTANCED || draw->count != PICTURE_VERTICES ||
        !wsmod_d3d11_mark_drawn(&g_fxaa_cache, context, &FXAA_GUID, &is_fxaa, sizeof is_fxaa)) {
        return nullptr;
    }
    UINT size[2];
    UINT steps;
    ID3D11ShaderResourceView* picture = screens_picture(context, size, &steps);
    if (!picture) {
        return nullptr;
    }
    const float brightest = wsmod_picture_range();
    if (brightest != g_brightest) {
        g_brightest = brightest;
        g_kept_last = false;
    }
    const bool worked_out = wsmod_cmaa2_passes_work_out(context, picture, size[0], size[1], brightest,
                                                        steps);
    ID3D11ShaderResourceView* mixed = worked_out ? mixed_with_last(context, picture, size) : nullptr;
    WSMOD_RELEASE(picture);
    if (!worked_out) {
        return nullptr;
    }
    g_bound = true;
    // by itself a frame flickers less if what stands out is softened, as FXAA does
    return wsmod_cmaa2_passes_bind(context, mixed ? mixed : wsmod_cmaa2_passes_result(), !mixed);
}

/// After that draw: puts back what before_draw bound.
///
/// @param context  The immediate context.
static void after_draw(ID3D11DeviceContext* context) {
    if (g_bound) {
        g_bound = false;
        wsmod_cmaa2_passes_unbind(context);
    }
}

/// At the end of each frame: what the next can use, the screen's size, and the off switch.
///
/// @param swap_chain  The swap chain shown.
static void before_present(IDXGISwapChain* swap_chain) {
    if (!g_context) {
        return;
    }
    g_kept_last = g_kept_now; // not after a frame without, as in a loading screen: what is kept is older then
    g_kept_now = false;
    g_seen_now = false;
    DXGI_SWAP_CHAIN_DESC desc;
    if (SUCCEEDED(IDXGISwapChain_GetDesc(swap_chain, &desc))) {
        g_screen_width = desc.BufferDesc.Width;
        g_screen_height = desc.BufferDesc.Height;
    }
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "cmaa2: off (" OFF_SWITCH_PATH " is there): the game's FXAA", "cmaa2: back on");
}

/// When the game makes its device: kept for the passes.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    wsmod_cmaa2_passes_device_made(device, wsmod_d3d11_context1(immediate));
    wsmod_last_frame_device_made(device, wsmod_d3d11_context1(immediate));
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
    (void)wsmod_render_stage_watch(WSMOD_STAGE_HAZE_LAID, world_lit); // else: each frame stays by itself
    if (wsmod_d3d11_listen("cmaa2", &LISTENER)) {
        wsmod_log("cmaa2: on: it takes the place of the game's FXAA, where that is on");
    }
}

const WSModFeature wsmod_cmaa2_feature = {
        .name = "cmaa2",
        .enabled_by_default = true,
        .description =
        "# On by default. Smooths jagged edges with Intel's CMAA2 in place of the game's FXAA, and mixes in a part of\n"
        "# the last frame, so that grass, thin things, and all that is far away flicker less as you move.\n"
        "# Keep FXAA on in the game's settings: CMAA2 takes its place, and its level then makes no difference.\n"
        "# While the game runs, creating the file wsmod\\cmaa2_off in the game folder brings FXAA back, to compare\n"
        "# (deleting it turns CMAA2 on again).\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
