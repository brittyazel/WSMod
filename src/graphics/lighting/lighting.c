// lighting.c - drawing the bloom's first step and the last colour pass from the 16-bit float light (see lighting.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting.h"

#include "clip_count.h"
#include "light_targets.h"
#include "lighting_shaders.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>
#include <string.h>

// which of the game's shaders below a shader is, is noted on it (a uint32_t)
static constexpr GUID SHADER_GUID = {
        .Data1 = 0x2d90a7c4, .Data2 = 0x51be, .Data3 = 0x4f63, .Data4 = {0x8a, 0x17, 0xe4, 0x0b, 0x96, 0x3c, 0x7d, 0x25}
    };

// the game's shaders that read the finished light, which ours are drawn in place of
typedef enum {
    SHADER_WORLD, // WorldPS#0, the last colour pass without a colour-grading table
    SHADER_WORLD_GRADED, // WorldPS#1, with one
    SHADER_BLOOM, // Downsample1_2PS#1, the bloom's first step
    SHADER_COUNT,
} GameShader;

static const char* const SHADER_NAMES[SHADER_COUNT] = {"WorldPS#0", "WorldPS#1", "Downsample1_2PS#1"};

// their DXBC checksums (bytes 4-19 of the bytecode), from WorldPS.ps_4_0.sho and Downsample1_2PS.ps_4_0.sho
static constexpr size_t CHECKSUM_AT = 4;
static constexpr size_t CHECKSUM_SIZE = 16;
static const uint8_t SHADER_CHECKSUMS[SHADER_COUNT][CHECKSUM_SIZE] = {
        {0x37, 0x59, 0x7e, 0x1d, 0x35, 0xd6, 0x2f, 0xfb, 0x82, 0xf3, 0x51, 0x27, 0x56, 0xde, 0x34, 0xcc},
        {0xbd, 0x07, 0x61, 0x45, 0xc7, 0xce, 0xbc, 0x46, 0xe8, 0x56, 0x2e, 0x66, 0xf8, 0x8d, 0x91, 0x34},
        {0xff, 0x35, 0x7c, 0xe0, 0xe5, 0x32, 0x71, 0x37, 0xe1, 0xae, 0x4c, 0xee, 0x88, 0x1d, 0x7b, 0x05},
    };

// lighting.hlsl's register for the settings: the last one, which the game leaves alone, so it stays bound after a draw
static constexpr UINT SETTINGS_SLOT = 13;
static_assert(sizeof(WSModLightingConstants) == 16, "lighting.hlsl's `settings` is four floats");

// while this file is there the picture is cut off as the game's own is, to compare
#define OFF_SWITCH_PATH "wsmod\\lighting_off"
static constexpr uint64_t SWITCH_INTERVAL_MS = 1000;

static WSModLightingOptions g_options;
static ID3D11PixelShader* g_shaders[SHADER_COUNT]; // drawn in place of the game's; nullptr: could not be made
static ID3D11Buffer* g_settings; // the constants for g_options
static ID3D11Buffer* g_original; // the constants for the game's own picture
static WSModFileSwitch g_off_switch;

// the shader the last draw had, and its mark; only touched on the thread that renders
static WSModD3D11MarkCache g_shader_cache;
static bool g_said_drawn[SHADER_COUNT];

/// When the game makes a pixel shader: notes on it which of the shaders we replace it is, if it is one.
///
/// @param device    The game's device (not used).
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (!bytecode || size < CHECKSUM_AT + CHECKSUM_SIZE) {
        return;
    }
    const uint8_t* checksum = (const uint8_t*)bytecode + CHECKSUM_AT;
    for (uint32_t which = 0; which < SHADER_COUNT; which++) {
        if (memcmp(checksum, SHADER_CHECKSUMS[which], CHECKSUM_SIZE) == 0) {
            wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SHADER_GUID, &which, sizeof which);
        }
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

/// Once a frame, at the last colour pass: looks for the off switch's file and counts the light (debug_log_clipped).
///
/// @param light  A view of the light target.
/// @param desc   The light target.
static void frame_lit(ID3D11ShaderResourceView* light, const D3D11_TEXTURE2D_DESC* desc) {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("lighting: %s", g_off_switch.on
                      ? "the light is cut off at white as in the game (" OFF_SWITCH_PATH " is there)"
                      : "the roll-off and the bloom limit are back on");
    }
    wsmod_clip_count_frame(light, desc->Width, desc->Height);
}

/// Before each of the game's draws: one that reads a 16-bit float light target with a shader we replace is made with
/// ours, the settings bound for it.
///
/// @param c  The game's immediate context (d3d11/hooks passes no other).
/// @return Our shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    uint32_t which = 0;
    if (!shader_drawn(c, &which)) {
        return nullptr;
    }
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 1, &light);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    ID3D11PixelShader* ours = nullptr;
    if (texture && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        if (which != SHADER_BLOOM) {
            frame_lit(light, &desc);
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

/// Makes a buffer of the shaders' constants, which never change.
///
/// @param device    The game's device.
/// @param original  For the game's own picture instead of the settings.
/// @return The buffer, or nullptr if it cannot be made (logged).
static ID3D11Buffer* make_constants(ID3D11Device* device, const bool original) {
    const WSModLightingConstants constants = wsmod_lighting_constants(&g_options, original);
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

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
    };

/// Reads the settings, checks the game's code, asks to be told about the game's device and hooks how the light targets
/// are made. The listener goes first: without it the picture could not be cut off at 1 again. Without the hook it finds
/// no 16-bit float light and does nothing.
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
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, SWITCH_INTERVAL_MS); // else: never there
    if (!wsmod_d3d11_listen("lighting", &LISTENER) || !wsmod_light_targets_install()) {
        return;
    }
    wsmod_log("lighting: on, colours above %u%% of white rolled off, bloom from light up to %u%% of white%s%s",
              g_options.highlight_start_percent, g_options.bloom_limit_percent,
              g_options.debug_show_clipped ? ", debug_show_clipped (yellow, orange, red, magenta: light cut off)" : "",
              g_options.debug_log_clipped ? ", debug_log_clipped" : "");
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
