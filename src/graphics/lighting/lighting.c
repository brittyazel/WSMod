// lighting.c - drawing the bloom's first step and the last colour pass from the 16-bit float light, and setting
// how the game's lights are shared out (see lighting.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting.h"

#include "clip_count.h"
#include "fog_patch.h"
#include "game_lights.h"
#include "light_targets.h"
#include "lighting_shaders.h"
#include "options.h"
#include "tune_file.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// which of the shaders below a shader is, is noted on it (a uint32_t)
static constexpr GUID SHADER_GUID = {
        .Data1 = 0x2d90a7c4, .Data2 = 0x51be, .Data3 = 0x4f63, .Data4 = {0x8a, 0x17, 0xe4, 0x0b, 0x96, 0x3c, 0x7d, 0x25}
    };

// the game's shaders that ours are drawn in place of: the first three read the finished light
typedef enum {
    SHADER_WORLD, // WorldPS#0, the last colour pass without a colour-grading table
    SHADER_WORLD_GRADED, // WorldPS#1, with one
    SHADER_BLOOM, // Downsample1_2PS#1, the bloom's first step
    SHADER_SKY, // SkyPS#0, the sky behind its clouds
    SHADER_SKY_HAZE, // SkyPS#1, the picture of it the haze takes its colour from
    SHADER_COUNT,
    // FogPS's variants with haze by distance, from here on; changed copies are drawn in place of them (fog_patch)
    SHADER_FOG = SHADER_COUNT,
} GameShader;

static const char* const SHADER_NAMES[SHADER_COUNT] = {
        "WorldPS#0", "WorldPS#1", "Downsample1_2PS#1", "SkyPS#0", "SkyPS#1",
    };

// their DXBC checksums (bytes 4-19 of the bytecode), in the order above, from their .ps_4_0.sho files
static constexpr size_t CHECKSUM_AT = 4;
static constexpr size_t CHECKSUM_SIZE = 16;
static const uint8_t SHADER_CHECKSUMS[SHADER_COUNT][CHECKSUM_SIZE] = {
        {0x37, 0x59, 0x7e, 0x1d, 0x35, 0xd6, 0x2f, 0xfb, 0x82, 0xf3, 0x51, 0x27, 0x56, 0xde, 0x34, 0xcc},
        {0xbd, 0x07, 0x61, 0x45, 0xc7, 0xce, 0xbc, 0x46, 0xe8, 0x56, 0x2e, 0x66, 0xf8, 0x8d, 0x91, 0x34},
        {0xff, 0x35, 0x7c, 0xe0, 0xe5, 0x32, 0x71, 0x37, 0xe1, 0xae, 0x4c, 0xee, 0x88, 0x1d, 0x7b, 0x05},
        {0x5e, 0x3f, 0x1e, 0x7a, 0xa8, 0x6c, 0xe9, 0x8e, 0xc0, 0x85, 0xfa, 0xac, 0x9d, 0xd4, 0xd1, 0x29},
        {0x54, 0x5c, 0xd3, 0xe1, 0x37, 0xa6, 0xc8, 0x53, 0xbc, 0x01, 0x67, 0x92, 0x50, 0x13, 0x5e, 0x3d},
    };

// lighting.hlsl's register for the settings. It stays bound after a draw, so it is one that none of the game's pixel
// shaders use (they use 0 to 3 and 13). In 13 it was the colour DefaultPS clears a picture to: portraits were lit on
// top of it and came out white
static constexpr UINT SETTINGS_SLOT = 12;
static_assert(sizeof(WSModLightingConstants) == 32, "lighting.hlsl's `settings` is eight floats");

// while this file is there the lights are the game's and the picture is cut off as its own is, to compare
#define OFF_SWITCH_PATH "wsmod\\lighting_off"
// while this one is there the lamps are
#define LAMPS_SWITCH_PATH "wsmod\\lighting_lamps_off"
// and while this one is, the haze
#define FOG_SWITCH_PATH "wsmod\\lighting_fog_off"
static constexpr uint64_t SWITCH_INTERVAL_MS = 250;

static WSModLightingOptions g_options; // from the settings
static WSModLightingOptions g_in_use; // the same, or as debug_tune's file has them
static ID3D11PixelShader* g_shaders[SHADER_COUNT]; // drawn in place of the game's; nullptr: could not be made
static ID3D11PixelShader* g_fog_shaders[WSMOD_FOG_VARIANTS]; // the changed copies
static ID3D11Buffer* g_settings; // the constants for g_in_use
static ID3D11Buffer* g_original; // the constants for the game's own picture
static WSModFileSwitch g_off_switch;
static WSModFileSwitch g_lamps_switch; // the lamps alone
static WSModFileSwitch g_fog_switch; // the haze alone
static bool g_in_world; // the player's character is in the world: not the login or the character screen

// the shader the last draw had, and its mark; only touched on the thread that renders
static WSModD3D11MarkCache g_shader_cache;
static bool g_said_drawn[SHADER_COUNT];

/// When the game makes one of the variants of FogPS with haze by distance: makes the changed copy of it.
///
/// @param device    The game's device.
/// @param bytecode  The variant's bytecode.
/// @param size      Its size in bytes.
/// @param variant   Its number.
static void make_fog_shader(ID3D11Device* device, const void* bytecode, const SIZE_T size, const int variant) {
    size_t patched_size = 0;
    void* patched = wsmod_fog_patch(bytecode, size, &patched_size);
    ID3D11PixelShader* shader = nullptr;
    if (!patched || FAILED(wsmod_d3d11_create_pixel_shader(device, patched, patched_size, &shader))) {
        shader = nullptr;
        wsmod_log("lighting: could not change the haze's shader %d: it stays the game's", variant);
    }
    free(patched);
    if (InterlockedCompareExchangePointer((void**)&g_fog_shaders[variant], shader, nullptr) != nullptr) {
        WSMOD_RELEASE(shader); // the game made the variant twice: the first copy may be in use
    }
}

/// When the game makes a pixel shader: notes on it which of the shaders we replace it is, if it is one.
///
/// @param device    The game's device.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (!bytecode || size < CHECKSUM_AT + CHECKSUM_SIZE) {
        return;
    }
    const uint8_t* checksum = (const uint8_t*)bytecode + CHECKSUM_AT;
    for (uint32_t which = 0; which < SHADER_COUNT; which++) {
        if (memcmp(checksum, SHADER_CHECKSUMS[which], CHECKSUM_SIZE) == 0) {
            wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SHADER_GUID, &which, sizeof which);
            return;
        }
    }
    const int fog = wsmod_fog_variant(bytecode, size);
    if (fog >= 0) {
        const uint32_t which = SHADER_FOG + (uint32_t)fog;
        make_fog_shader(device, bytecode, size, fog);
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SHADER_GUID, &which, sizeof which);
    }
}

/// Which of the shaders we replace the draw is made with.
///
/// @param c      The game's immediate context.
/// @param which  Receives the shader (a GameShader).
/// @return False if it is made with another shader.
static bool shader_drawn(ID3D11DeviceContext* c, uint32_t* which) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    const bool found = wsmod_d3d11_mark_cached(&g_shader_cache, (ID3D11DeviceChild*)bound, &SHADER_GUID, which,
                                               sizeof *which);
    WSMOD_RELEASE(bound);
    return found;
}

/// Makes a buffer of the shaders' constants, which never change.
///
/// @param device    The game's device.
/// @param original  For the game's own picture instead of the settings.
/// @return The buffer, or nullptr if it cannot be made (logged).
static ID3D11Buffer* make_constants(ID3D11Device* device, const bool original) {
    const WSModLightingConstants constants = wsmod_lighting_constants(&g_in_use, original);
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = sizeof constants, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &constants};
    ID3D11Buffer* buffer = nullptr;
    const HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, &data, &buffer);
    if (FAILED(hr)) {
        wsmod_log("lighting: could not make the shaders' constants (0x%08lx); the game's shaders are drawn",
                  (unsigned long)hr);
        return nullptr;
    }
    return buffer;
}

/// Shares the game's lights out by the settings in use. They stay the game's while the off switch's file is there, and
/// outside the world: the character screen is lit by strong coloured lamps close by, which made faces a flat pink when
/// they were made stronger.
static void set_lights() {
    WSModLightBalance balance = wsmod_lighting_balance(&g_in_use);
    if (g_lamps_switch.on) {
        balance.lamp_night = 1.0f;
        balance.lamp_day = 1.0f;
        balance.lamp_reach = 1.0f;
    }
    if (g_fog_switch.on) {
        balance.fog_to_view = false;
        balance.sky_haze = 0.0f;
    }
    wsmod_game_lights_set(g_in_world && !g_off_switch.on ? &balance : nullptr);
}

/// Makes the shaders' constants again after debug_tune's file changed the settings in use. If that fails the last ones
/// stay.
///
/// @param c  The game's immediate context.
static void remake_constants(ID3D11DeviceContext* c) {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(c, &device);
    ID3D11Buffer* made = make_constants(device, false);
    WSMOD_RELEASE(device);
    if (made) {
        WSMOD_RELEASE(g_settings);
        g_settings = made;
    }
}

/// Once a frame, at the last colour pass: looks for the off switches' files and debug_tune's, and whether the player is
/// in the world, and counts the light (debug_log_clipped).
///
/// @param c      The game's immediate context.
/// @param light  A view of the light target.
/// @param desc   The light target.
static void frame_lit(ID3D11DeviceContext* c, ID3D11ShaderResourceView* light, const D3D11_TEXTURE2D_DESC* desc) {
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("lighting: %s", g_off_switch.on
                      ? "off, the light is the game's (" OFF_SWITCH_PATH " is there)"
                      : "back on");
        set_lights();
    }
    if (wsmod_file_switch_changed(&g_lamps_switch, now_ms)) {
        wsmod_log("lighting: %s", g_lamps_switch.on ? "lamps are the game's (" LAMPS_SWITCH_PATH " is there)"
                                                    : "lamps are ours again");
        set_lights();
    }
    if (wsmod_file_switch_changed(&g_fog_switch, now_ms)) {
        wsmod_log("lighting: %s", g_fog_switch.on ? "the haze is the game's (" FOG_SWITCH_PATH " is there)"
                                                  : "the haze is further away again");
        set_lights();
    }
    const bool in_world = wsmod_scene_view_player() != nullptr;
    if (in_world != g_in_world) {
        g_in_world = in_world;
        wsmod_log("lighting: %s", in_world ? "in the world, the lights are shared out anew"
                                           : "outside the world, the lights are the game's");
        set_lights();
    }
    if (g_options.debug_tune && wsmod_lighting_tune(now_ms, &g_options, &g_in_use)) {
        set_lights();
        remake_constants(c);
    }
    wsmod_clip_count_frame(light, desc->Width, desc->Height);
}

/// What to draw the sky with.
///
/// @param c      The game's immediate context.
/// @param which  SHADER_SKY or SHADER_SKY_HAZE.
/// @return Our shader with its settings bound, or nullptr for the game's.
static ID3D11PixelShader* sky_shader(ID3D11DeviceContext* c, const uint32_t which) {
    if (!g_in_world || g_off_switch.on || !g_shaders[which]) {
        return nullptr;
    }
    ID3D11DeviceContext_PSSetConstantBuffers(c, SETTINGS_SLOT, 1, &g_settings);
    if (!g_said_drawn[which]) {
        g_said_drawn[which] = true;
        wsmod_log("lighting: drawing our copy of %s", SHADER_NAMES[which]);
    }
    return g_shaders[which];
}

/// What to draw the haze with.
///
/// @param variant  The variant of FogPS the game draws it with.
/// @return Our copy, or nullptr for the game's.
static ID3D11PixelShader* fog_shader(const uint32_t variant) {
    const bool ours = g_in_world && !g_off_switch.on && !g_fog_switch.on && !g_in_use.fog_overhead &&
        wsmod_game_lights_haze_is_ordinary();
    if (!ours || variant >= WSMOD_FOG_VARIANTS || !g_fog_shaders[variant]) {
        return nullptr;
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("lighting: the haze goes by distance along the ground");
    }
    return g_fog_shaders[variant];
}

/// Before each of the game's draws: one of the haze is made with our copy of its shader, and one that reads a 16-bit
/// float light target with a shader we replace with ours, the settings bound for it.
///
/// @param c  The game's immediate context (d3d11/hooks passes no other).
/// @return Our shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    uint32_t which = 0;
    if (!shader_drawn(c, &which)) {
        return nullptr;
    }
    if (which >= SHADER_FOG) {
        return fog_shader(which - SHADER_FOG);
    }
    if (which == SHADER_SKY || which == SHADER_SKY_HAZE) {
        return sky_shader(c, which);
    }
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 1, &light);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    ID3D11PixelShader* ours = nullptr;
    if (texture && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        if (which != SHADER_BLOOM) {
            frame_lit(c, light, &desc);
        }
        ours = g_shaders[which];
    }
    if (ours) {
        ID3D11Buffer* settings = g_off_switch.on ? g_original : g_settings;
        ID3D11DeviceContext_PSSetConstantBuffers(c, SETTINGS_SLOT, 1, &settings);
        if (!g_said_drawn[which]) {
            g_said_drawn[which] = true;
            wsmod_log("lighting: drawing our copy of %s from the 16-bit float light (%ux%u)", SHADER_NAMES[which],
                      desc.Width, desc.Height);
        }
    }
    WSMOD_RELEASE(texture);
    WSMOD_RELEASE(light);
    return ours;
}

/// Makes one of our shaders.
///
/// @param device    The game's device.
/// @param which     The game's shader it stands for.
/// @param bytecode  Its bytecode.
/// @param size      The bytecode's size in bytes.
static void make_shader(ID3D11Device* device, const GameShader which, const void* bytecode, const SIZE_T size) {
    const HRESULT hr = wsmod_d3d11_create_pixel_shader(device, bytecode, size, &g_shaders[which]);
    if (FAILED(hr)) {
        g_shaders[which] = nullptr;
        wsmod_log("lighting: could not make our copy of %s (0x%08lx); the game's is drawn", SHADER_NAMES[which],
                  (unsigned long)hr);
    }
}

/// When the game makes its device: the constants, our shaders (the ones that paint, with debug_show_clipped) and what
/// counting needs. Without the constants no shader is made: they would read a start of 0 and dim everything.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_settings = make_constants(device, false);
    g_original = make_constants(device, true);
    if (g_settings && g_original) {
        make_shader(device, SHADER_BLOOM, lighting_bloom_ps, sizeof lighting_bloom_ps);
        make_shader(device, SHADER_SKY, lighting_sky_ps, sizeof lighting_sky_ps);
        make_shader(device, SHADER_SKY_HAZE, lighting_sky_haze_ps, sizeof lighting_sky_haze_ps);
        if (g_options.debug_show_clipped) {
            make_shader(device, SHADER_WORLD, lighting_world_show_ps, sizeof lighting_world_show_ps);
            make_shader(device, SHADER_WORLD_GRADED, lighting_world_graded_show_ps,
                        sizeof lighting_world_graded_show_ps);
        } else {
            make_shader(device, SHADER_WORLD, lighting_world_ps, sizeof lighting_world_ps);
            make_shader(device, SHADER_WORLD_GRADED, lighting_world_graded_ps, sizeof lighting_world_graded_ps);
        }
    }
    if (g_options.debug_log_clipped && wsmod_clip_count_init(device, immediate)) {
        wsmod_log("lighting: counting the light brighter than white, logged every 10 seconds");
    }
}

/// When the game makes another device in place of the first: nothing is drawn with our shaders after this, so the
/// lights are the game's again, and so are the light targets it makes for the new one. (They would hold light above 1,
/// which only our shaders cut off, and the off switch's file is not looked for any more.)
static void device_lost() {
    wsmod_light_targets_stop();
    wsmod_game_lights_set(nullptr);
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw,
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
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, SWITCH_INTERVAL_MS);
    (void)wsmod_file_switch_init(&g_lamps_switch, LAMPS_SWITCH_PATH, SWITCH_INTERVAL_MS);
    (void)wsmod_file_switch_init(&g_fog_switch, FOG_SWITCH_PATH, SWITCH_INTERVAL_MS);
    g_in_use = g_options;
    if (!wsmod_d3d11_listen("lighting", &LISTENER) || !wsmod_light_targets_install()) {
        return;
    }
    if (wsmod_game_lights_install()) {
        wsmod_log("lighting: the sun gets %u%% of the sky's light from its side, %u%% of the rest stays, the haze goes "
                  "to the view distance, lamps outdoors are %u%% as strong at night and %u%% by day and reach %u%% as "
                  "far",
                  g_options.sun_from_sky_percent, g_options.sky_percent, g_options.lamp_night_percent,
                  g_options.lamp_day_percent, g_options.lamp_reach_percent);
    }
    wsmod_log("lighting: on, colours above %u%% of white rolled off, bloom from light up to %u%% of white%s%s%s",
              g_options.highlight_start_percent, g_options.bloom_limit_percent,
              g_options.debug_show_clipped ? ", debug_show_clipped (yellow, orange, red, magenta: light cut off)" : "",
              g_options.debug_log_clipped ? ", debug_log_clipped" : "",
              g_options.debug_tune ? ", debug_tune (wsmod\\lighting_tune.txt)" : "");
}

const WSModFeature wsmod_lighting_feature = {
        .name = "lighting",
        .enabled_by_default = false,
        .description = WSMOD_LIGHTING_DESCRIPTION,
        .default_settings = WSMOD_LIGHTING_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_LIGHTING_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_LIGHTING_KEYS,
        .apply = apply,
    };
