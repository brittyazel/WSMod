// distance_render.c - see distance_render.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "distance_render.h"

#include "far_land.h"
#include "fog_shader.h"
#include "haze_hook.h"
#include "land_ground.h"
#include "object_fade.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

// what a shader is to us is noted on it (a uint32_t)
static constexpr uint32_t MARK_FAR_LAND = 1; ///< One of LandLowPS's variants.
static constexpr uint32_t MARK_FOG = 2; ///< One of FogPS's (fog_shader).
static constexpr GUID SHADER_GUID = {
        .Data1 = 0x6b1f42e9, .Data2 = 0x0c37, .Data3 = 0x4d8a, .Data4 = {0x91, 0x5e, 0x27, 0xd3, 0x48, 0xba, 0x06, 0xf1}
    };

/// The comment written above the [distance_render] line in a new settings.ini.
#define DESCRIPTION \
    "# Off by default: an experiment. No wall of haze: the land goes on behind the view distance, roughly but\n" \
    "# in its colours, and the view distance is how far trees, buildings and details are drawn\n"

#define OFF_SWITCH_PATH "wsmod\\distance_render_off"
static constexpr uint64_t SWITCH_INTERVAL_MS = 250;

static WSModFileSwitch g_off_switch;
static bool g_land_known; ///< The code the far land needs is the build this knows.
static bool g_device_ready; ///< The game's device is there, and the first one.
static bool g_fog_laid; ///< The last draw laid the haze over the lit world.
static bool g_on; ///< In the world, and not switched off.
static WSModD3D11MarkCache g_shader_cache; ///< Only touched on the thread that renders.

/// When the game makes a pixel shader: notes on it what it is to us.
///
/// @param device    Unused.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    uint32_t mark;
    if (wsmod_is_far_land_shader(bytecode, size)) {
        mark = MARK_FAR_LAND;
    } else if (wsmod_is_fog_shader(bytecode, size)) {
        mark = MARK_FOG;
    } else {
        return;
    }
    wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SHADER_GUID, &mark, sizeof mark);
}

/// Before each of the game's draws: the far land is drawn before the game's, and the world blended into it before the
/// first draw after the haze.
///
/// @param c  The game's immediate context.
/// @return Our shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (!g_on || !g_land_known) {
        return nullptr;
    }
    uint32_t mark = 0; // for any other shader
    (void)wsmod_d3d11_mark_drawn(&g_shader_cache, c, &SHADER_GUID, &mark, sizeof mark);
    if (mark == MARK_FOG) {
        g_fog_laid = true;
        return nullptr;
    }
    if (g_fog_laid) {
        g_fog_laid = false;
        wsmod_far_land_blend(c);
    }
    return mark == MARK_FAR_LAND ? wsmod_far_land_draw(c) : nullptr;
}

/// Before the game sets render targets: if the haze was the last on the old ones, the world is blended now.
///
/// @param c        The game's immediate context.
/// @param count    Unused.
/// @param targets  Unused.
/// @param depth    Unused.
static void before_set_targets(ID3D11DeviceContext* c, [[maybe_unused]] const UINT count,
                               [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                               [[maybe_unused]] ID3D11DepthStencilView* depth) {
    if (g_fog_laid) {
        g_fog_laid = false;
        wsmod_far_land_blend(c);
    }
}

/// At the end of each frame: looks for the off switch and whether the player is in the world, and sets the haze.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    if (!g_device_ready) {
        return;
    }
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("distance_render: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    const bool in_world = wsmod_world_player() != nullptr;
    g_on = !g_off_switch.on && in_world;
    const bool land = wsmod_far_land_frame_end(g_on);
    if (!in_world) {
        wsmod_land_ground_pause();
    }
    g_fog_laid = false;
    wsmod_haze_hook_set(g_on, land);
    wsmod_object_fade_set(g_on && land); // else the fade into the sky hides what is half there
}

/// When the game makes its device: what the far land is drawn with.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_land_known = g_land_known && wsmod_far_land_init(device, immediate);
    g_device_ready = true;
}

/// When the game makes another device in place of the first: nothing is drawn with our shaders after this, so the haze
/// is the game's again too.
static void device_lost() {
    g_device_ready = false;
    g_on = false;
    wsmod_haze_hook_set(false, false);
    wsmod_object_fade_set(false);
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .before_set_targets = before_set_targets, .before_present = before_present,
    };

/// Asks to be told about the game's device, and hooks the haze.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_scene_view_known()) {
        wsmod_log("distance_render: the scene's code is not the build this knows, nothing changed");
        return;
    }
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, SWITCH_INTERVAL_MS);
    if (!wsmod_d3d11_listen("distance_render", &LISTENER) || !wsmod_haze_hook_install()) {
        return;
    }
    g_land_known = wsmod_land_ground_known();
    (void)wsmod_object_fade_install(); // else: as in the game
    wsmod_log("distance_render: on, a thin haze%s",
              g_land_known ? ", and the world goes over into the far land" : ", the far land is the game's");
}

const WSModFeature wsmod_distance_render_feature = {
        .name = "distance_render",
        .enabled_by_default = false,
        .description = DESCRIPTION,
        .default_settings = "",
        .apply = apply,
    };
