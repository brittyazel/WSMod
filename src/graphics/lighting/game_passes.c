// game_passes.c - see game_passes.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_passes.h"

#include "lighting_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/picture_shaders.h"
#include "../../platform/log.h"
#include "../../utils/dxbc.h"

#include <stdint.h>
#include <string.h>

/// Which of the passes a shader is for, as noted on it (a uint32_t).
static constexpr GUID PASS_GUID = {
        .Data1 = 0x2d90a7c4, .Data2 = 0x51be, .Data3 = 0x4f63, .Data4 = {0x8a, 0x17, 0xe4, 0x0b, 0x96, 0x3c, 0x7d, 0x25}
    };

static_assert(WSMOD_PASS_WORLD == (int)WSMOD_PICTURE_WORLD &&
              WSMOD_PASS_WORLD_GRADED == (int)WSMOD_PICTURE_WORLD_GRADED &&
              WSMOD_PASS_BLOOM == (int)WSMOD_PICTURE_BLOOM,
              "the first three are game/picture_shaders' own");

/// The game's shader of a pass, and ours.
typedef struct {
    const char* name;
    const void* bytecode;
    SIZE_T size;
} PassShader;

static const PassShader SHADERS[WSMOD_PASSES] = {
        [WSMOD_PASS_WORLD] = {"WorldPS#0", lighting_world_ps, sizeof lighting_world_ps},
        [WSMOD_PASS_WORLD_GRADED] = {"WorldPS#1", lighting_world_graded_ps, sizeof lighting_world_graded_ps},
        [WSMOD_PASS_BLOOM] = {"Downsample1_2PS#1", lighting_bloom_ps, sizeof lighting_bloom_ps},
        [WSMOD_PASS_SKY] = {"SkyPS#0", lighting_sky_ps, sizeof lighting_sky_ps},
        [WSMOD_PASS_SKY_HAZE] = {"SkyPS#1", lighting_sky_haze_ps, sizeof lighting_sky_haze_ps},
    };

/// The sky's two, by their DXBC checksums, from SkyPS.ps_4_0.sho (game/picture_shaders knows the first three).
static constexpr size_t SKY_SHADERS = WSMOD_PASSES - WSMOD_PASS_SKY;
static const uint8_t SKY_CHECKSUMS[SKY_SHADERS][WSMOD_DXBC_CHECKSUM_SIZE] = {
        {0x5e, 0x3f, 0x1e, 0x7a, 0xa8, 0x6c, 0xe9, 0x8e, 0xc0, 0x85, 0xfa, 0xac, 0x9d, 0xd4, 0xd1, 0x29},
        {0x54, 0x5c, 0xd3, 0xe1, 0x37, 0xa6, 0xc8, 0x53, 0xbc, 0x01, 0x67, 0x92, 0x50, 0x13, 0x5e, 0x3d},
    };

/// lighting.hlsl's register for the settings. It stays bound after a draw, so it is one that none of the game's pixel
/// shaders use (they use 0 to 3 and 13). In 13 it was the color DefaultPS clears a picture to: portraits were lit on
/// top of it and came out white.
static constexpr UINT SETTINGS_SLOT = 12;
static_assert(sizeof(WSModLightingConstants) == 48, "lighting.hlsl's `settings` is three rows of four floats");

static ID3D11PixelShader* g_shaders[WSMOD_PASSES]; ///< Ours; nullptr: could not be made.
static WSModLightingConstants g_constants; ///< What g_settings holds.
static ID3D11Buffer* g_settings;
static ID3D11Buffer* g_original; ///< The constants for the game's own picture.

/// The shader the last draw had, and its mark; only touched on the thread that renders.
static WSModD3D11MarkCache g_shader_cache;
static bool g_said_drawn[WSMOD_PASSES];

/// By its checksum.
void wsmod_game_passes_shader_made(const void* bytecode, const SIZE_T size, ID3D11PixelShader* shader) {
    const int sky = wsmod_dxbc_which(bytecode, size, SKY_CHECKSUMS, SKY_SHADERS);
    const int found = sky >= 0 ? WSMOD_PASS_SKY + sky : (int)wsmod_picture_shader(bytecode, size);
    if (found >= 0) {
        const uint32_t pass = (uint32_t)found;
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &PASS_GUID, &pass, sizeof pass);
    }
}

/// Makes a buffer of the shaders' constants.
///
/// @param device     The game's device.
/// @param constants  The constants.
/// @return The buffer, or nullptr if it cannot be made (logged).
static ID3D11Buffer* make_constants(ID3D11Device* device, const WSModLightingConstants* constants) {
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = sizeof *constants, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = constants};
    ID3D11Buffer* buffer = nullptr;
    const HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, &data, &buffer);
    if (FAILED(hr)) {
        wsmod_log("lighting: could not make the shaders' constants (0x%08lx); the game's shaders are drawn",
                  (unsigned long)hr);
        return nullptr;
    }
    return buffer;
}

/// Without the constants no shader is made: they would read a limit of 0 and leave everything black.
void wsmod_game_passes_device_made(ID3D11Device* device, const WSModLightingOptions* options) {
    g_constants = wsmod_lighting_constants(options, false, 0.0f, 1.0f);
    const WSModLightingConstants original = wsmod_lighting_constants(options, true, 0.0f, 1.0f);
    g_settings = make_constants(device, &g_constants);
    g_original = make_constants(device, &original);
    if (!g_settings || !g_original) {
        return;
    }
    for (size_t pass = 0; pass < WSMOD_PASSES; pass++) {
        const PassShader* ours = &SHADERS[pass];
        const HRESULT hr = wsmod_d3d11_create_pixel_shader(device, ours->bytecode, ours->size, &g_shaders[pass]);
        if (FAILED(hr)) {
            g_shaders[pass] = nullptr;
            wsmod_log("lighting: could not make our copy of %s (0x%08lx); the game's is drawn", ours->name,
                      (unsigned long)hr);
        }
    }
}

/// Written only when they are others than before.
void wsmod_game_passes_set(ID3D11DeviceContext* context, const WSModLightingOptions* options, const float day,
                           const float brightest, const WSModGlowUse glow) {
    WSModLightingConstants constants = wsmod_lighting_constants(options, false, day, brightest);
    if (glow != WSMOD_GLOW_RAISED) {
        constants.glow = glow == WSMOD_GLOW_ALONE ? -1.0f : 1.0f;
    }
    if (!g_settings || memcmp(&constants, &g_constants, sizeof constants) == 0) {
        return;
    }
    g_constants = constants;
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_settings, 0, nullptr, &constants, 0, 0);
}

/// Whether the light a draw reads is in a 16-bit float target.
///
/// @param context  The game's immediate context.
/// @return True if so.
static bool reads_float_light(ID3D11DeviceContext* context) {
    ID3D11ShaderResourceView* light = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &light);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)light, &desc);
    const bool is_float = texture && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    WSMOD_RELEASE(texture);
    WSMOD_RELEASE(light);
    return is_float;
}

/// By the note on its shader; the sky's read no light.
WSModGamePass wsmod_game_passes_drawn(ID3D11DeviceContext* context) {
    uint32_t noted = 0;
    if (!wsmod_d3d11_mark_drawn(&g_shader_cache, context, &PASS_GUID, &noted, sizeof noted)) {
        return WSMOD_PASSES;
    }
    const WSModGamePass pass = (WSModGamePass)noted;
    const bool paints_sky = pass == WSMOD_PASS_SKY || pass == WSMOD_PASS_SKY_HAZE;
    return paints_sky || reads_float_light(context) ? pass : WSMOD_PASSES;
}

/// Logs each the first time.
ID3D11PixelShader* wsmod_game_passes_shader(ID3D11DeviceContext* context, const WSModGamePass pass,
                                            const bool original) {
    if (!g_shaders[pass]) {
        return nullptr;
    }
    ID3D11Buffer* settings = original ? g_original : g_settings;
    ID3D11DeviceContext_PSSetConstantBuffers(context, SETTINGS_SLOT, 1, &settings);
    if (!g_said_drawn[pass]) {
        g_said_drawn[pass] = true;
        ID3D11RenderTargetView* target = nullptr;
        D3D11_TEXTURE2D_DESC into = {};
        ID3D11DeviceContext_OMGetRenderTargets(context, 1, &target, nullptr);
        ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)target, &into);
        wsmod_log("lighting: drawing our copy of %s into %ux%u, format %u", SHADERS[pass].name, into.Width, into.Height,
                  (unsigned)into.Format);
        WSMOD_RELEASE(texture);
        WSMOD_RELEASE(target);
    }
    return g_shaders[pass];
}
