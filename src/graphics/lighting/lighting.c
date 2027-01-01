// lighting.c - the settings, the switches, and when the light is ours (see lighting.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting.h"

#include "game_lights.h"
#include "game_passes.h"
#include "surface_glow.h"
#include "hdr_output.h"
#include "light_targets.h"
#include "options.h"
#include "tune_file.h"
#include "world_skies.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/far_glow.h"
#include "../../platform/game/sky_things.h"
#include "../../platform/game/picture_range.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

// while this file is there the lights are the game's and the picture is cut off as its own is, to compare
#define OFF_SWITCH_PATH "wsmod\\lighting_off"
// while this one is there rooms glow as in the game
#define ROOM_GLOW_SWITCH_PATH "wsmod\\lighting_room_glow_off"
// while this one is there frames are shown without HDR
#define HDR_SWITCH_PATH "wsmod\\lighting_hdr_off"

static WSModLightingOptions g_options; // from the settings
static WSModLightingOptions g_in_use; // the same, or as debug_tune's file has them
static WSModFileSwitch g_off_switch;
static WSModFileSwitch g_room_glow_switch; // the glow in rooms alone
static WSModFileSwitch g_hdr_switch; // HDR alone
static ID3D11DeviceContext* g_context; // the game's immediate one; nullptr without a device
static bool g_glow_bound; // for the draw that is next
static bool g_in_world; // the player's character is in the world: not the login or the character screen

/// Whether the light is ours: in the world, without the off switch's file.
///
/// @return False if it is the game's.
static bool light_is_ours() {
    return g_in_world && !g_off_switch.on;
}

/// Shares the game's lights out by the settings in use, and changes its skies. They stay the game's while the off
/// switch's file is there, and outside the world: the character screen is lit by strong colored lamps close by, which
/// made faces a flat pink when they were made stronger.
static void set_lights() {
    const WSModLightBalance balance = wsmod_lighting_balance(&g_in_use);
    WSModSkiesLook skies = wsmod_lighting_skies(&g_in_use);
    if (g_room_glow_switch.on) {
        skies.room_glow = 0.0f;
    }
    const bool ours = light_is_ours();
    wsmod_game_lights_set(ours ? &balance : nullptr);
    wsmod_world_skies_set(ours ? &skies : nullptr);
}

/// Once a frame, at the last color pass: looks for the off switches' files and debug_tune's, and whether the player is
/// in the world.
///
/// @param context  The game's immediate context.
static void frame_lit(ID3D11DeviceContext* context) {
    const uint64_t now_ms = GetTickCount64();
    const bool turned = wsmod_file_switch_follow(&g_off_switch, now_ms,
                                                 "lighting: off, the light is the game's (" OFF_SWITCH_PATH
                                                 " is there)", "lighting: back on");
    const bool glow_turned = wsmod_file_switch_follow(&g_room_glow_switch, now_ms,
                                                      "lighting: rooms glow as in the game (" ROOM_GLOW_SWITCH_PATH
                                                      " is there)", "lighting: less light glows in rooms again");
    if (turned || glow_turned) {
        set_lights();
    }
    const bool in_world = wsmod_world_player() != nullptr;
    if (in_world != g_in_world) {
        g_in_world = in_world;
        wsmod_log("lighting: %s", in_world
                                      ? "in the world, the lights are shared out anew"
                                      : "outside the world, the lights are the game's");
        set_lights();
    }
    if (g_options.debug_tune && wsmod_lighting_tune(now_ms, &g_options, &g_in_use)) {
        set_lights();
    }
    wsmod_world_skies_frame_end();
    const float brightest = wsmod_hdr_output_brightest();
    wsmod_picture_range_set(g_off_switch.on ? 1.0f : brightest);
    const WSModGlowUse glow = wsmod_surface_glow_bind(context);
    wsmod_game_passes_set(context, &g_in_use, wsmod_game_lights_day(), brightest, glow);
    g_glow_bound = true;
    const WSModLightingConstants constants = wsmod_lighting_constants(&g_in_use, false, 0.0f, brightest);
    const WSModSkiesGlow outdoors = wsmod_world_skies_glow();
    const WSModFarGlow far_glow = wsmod_lighting_far_glow(&g_in_use, &constants, &outdoors);
    wsmod_far_glow_set(light_is_ours() ? &far_glow : nullptr);
}

/// When the game makes a pixel shader.
///
/// @param device    Unused.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    wsmod_game_passes_shader_made(bytecode, size, shader);
    wsmod_surface_glow_shader_made(bytecode, size, shader);
}

/// Before each of the game's draws: one of game_passes' is made with our shader. The sky's only while the light is
/// ours; what reads the light always, as the game's own shaders are made for light that is cut off at white: with the
/// off switch ours gives the game's own picture.
///
/// @param context  The game's immediate context (d3d11/hooks passes no other).
/// @return Our shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    wsmod_surface_glow_drawn(context);
    const WSModGamePass pass = wsmod_game_passes_drawn(context);
    switch (pass) {
    case WSMOD_PASS_WORLD:
    case WSMOD_PASS_WORLD_GRADED:
        frame_lit(context);
        return wsmod_game_passes_shader(context, pass, g_off_switch.on);
    case WSMOD_PASS_BLOOM:
        // with the game's own light there are no halos
        if (light_is_ours()) {
            (void)wsmod_surface_glow_bind(context);
            g_glow_bound = true;
        }
        return wsmod_game_passes_shader(context, pass, g_off_switch.on);
    case WSMOD_PASS_SKY:
    case WSMOD_PASS_SKY_HAZE:
        return light_is_ours() ? wsmod_game_passes_shader(context, pass, false) : nullptr;
    case WSMOD_PASSES:
        break;
    }
    return nullptr;
}

/// After each draw: the copy of the surfaces is bound for the passes that read it alone.
///
/// @param context  The game's immediate context.
static void after_draw(ID3D11DeviceContext* context) {
    if (g_glow_bound) {
        g_glow_bound = false;
        wsmod_surface_glow_unbind(context);
    }
}

/// When the game makes its device.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    wsmod_game_passes_device_made(device, &g_in_use);
    if (g_options.hdr) {
        wsmod_hdr_output_device_made(device, immediate);
    }
}

/// When the game makes another device in place of the first: nothing is drawn with our shaders after this, so the
/// lights are the game's again, and so are the light targets it makes for the new one. (They would hold light above 1,
/// which only our shaders cut off, and the off switch's file is not looked for any more.)
static void device_lost() {
    wsmod_light_targets_stop();
    wsmod_hdr_output_device_lost();
    wsmod_surface_glow_device_lost();
    g_context = nullptr;
    wsmod_game_lights_set(nullptr);
    wsmod_world_skies_set(nullptr);
    wsmod_far_glow_set(nullptr);
}

/// Once a frame: what is known of the skies' models is for as long as they are there; and the frame is shown in HDR.
///
/// @param swap_chain  The swap chain shown.
static void before_present(IDXGISwapChain* swap_chain) {
    wsmod_sky_things_age();
    if (g_context) {
        const bool halos = light_is_ours() && g_in_use.halo_percent > 100;
        DXGI_SWAP_CHAIN_DESC desc = {}; // else: no size is the screen's
        (void)IDXGISwapChain_GetDesc(swap_chain, &desc);
        wsmod_surface_glow_frame_end(g_context, desc.BufferDesc.Width, desc.BufferDesc.Height,
                                     halos || wsmod_hdr_output_brightest() > 1.0f);
    }
    if (g_options.hdr) {
        (void)wsmod_file_switch_follow(&g_hdr_switch, GetTickCount64(),
                                       "lighting: HDR off (" HDR_SWITCH_PATH " is there)", "lighting: HDR back on");
        wsmod_hdr_output_show(swap_chain, &g_in_use, g_hdr_switch.on);
    }
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .after_draw = after_draw, .before_present = before_present,
    };

/// Reads the settings, checks the game's code, asks to be told about the game's device, and hooks how the light targets
/// are made and how the lights are handed to the renderer. The listener goes first: without it the picture could not be
/// cut off at 1 again. Without the light targets it finds no 16-bit float light and does nothing, so the lights, whose
/// off switch it reads, stay the game's too.
///
/// @param settings  The [lighting] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_lighting_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("lighting: [lighting] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_light_targets_known()) {
        wsmod_log("lighting: the renderer's target code is not the build this knows, nothing changed");
        return;
    }
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH);
    (void)wsmod_file_switch_init(&g_room_glow_switch, ROOM_GLOW_SWITCH_PATH);
    g_in_use = g_options;
    if (!wsmod_d3d11_listen("lighting", &LISTENER) || !wsmod_light_targets_install()) {
        return;
    }
    if (g_options.hdr) {
        (void)wsmod_file_switch_init(&g_hdr_switch, HDR_SWITCH_PATH); // else: never there
        (void)wsmod_hdr_output_install(); // else: logged, and frames are shown as the game does
    }
    const bool skies_known = wsmod_world_skies_install(); // the lights go by the day in them
    if (skies_known) {
        wsmod_log("lighting: light glows in rooms from %u%% of what it takes outdoors on",
                  g_options.room_glow_start_percent);
    }
    if (skies_known && wsmod_game_lights_install()) {
        wsmod_log("lighting: the sun gets %u%% of the sky's light from its side; lamps outdoors "
                  "bring the ground to %u%% of white at most, are %u%% to %u%% as strong, and reach %u%% as far",
                  g_options.sun_from_sky_percent, g_options.ground_most_percent,
                  g_options.lamp_least_percent, g_options.lamp_most_percent, g_options.lamp_reach_percent);
    }
    wsmod_log("lighting: on, colors past white keep %u%% of their hue, bloom from light up to %u%% of white%s",
              g_options.keep_hue_percent, g_options.bloom_limit_percent,
              g_options.debug_tune ? ", debug_tune (wsmod\\lighting_tune.txt)" : "");
}

/// The defaults it changed: off until 0.4.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.4.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_lighting_feature = {
        .name = "lighting",
        .enabled_by_default = true,
        .description = WSMOD_LIGHTING_DESCRIPTION,
        .default_settings = WSMOD_LIGHTING_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_LIGHTING_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
