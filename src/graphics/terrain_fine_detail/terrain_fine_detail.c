// terrain_fine_detail.c - patching the game's terrain shaders and drawing with them (see terrain_fine_detail.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "terrain_fine_detail.h"

#include "land_patch.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>
#include <stdlib.h>

// where the patched shader is kept on the game's (an interface, so it lives as long as the game's shader does)
static constexpr GUID DETAIL_GUID = {
        .Data1 = 0x6c1f3b52, .Data2 = 0x9a4e, .Data3 = 0x4d17, .Data4 = {0xb2, 0x8e, 0x3f, 0x51, 0x0c, 0x77, 0xd4, 0x9a}
    };


// The grain's settings, fixed: added as it is, 8x finer than the ground's textures (turned by the matrix (8 -3; 3 8),
// so 8.54x; at 4x small copies of a texture's own shapes, such as clover leaves, could be made out), fading in from
// where a texel spans half a pixel to where it spans about four, to the bumps too. A reach of 4 showed it twice as
// far but cost about twice as much GPU time (measured). A bicubic read of the magnified ground,
// with a light unsharp mask, was tried and dropped: no visible difference, for up to six more reads per layer
static WSModLandDetail g_detail = {.scale = 8.0f, .strength = 1.0f, .reach = 2.0f, .normals = true};

static atomic_bool g_said_patched;
static atomic_bool g_said_failed;

// the shader the last draw had and the one drawn in its place (detail_for); only touched on the thread that renders
static WSModD3D11MarkCache g_detail_cache;

/// When the game makes a pixel shader: if it is a terrain shader, makes it again with detail and keeps that on it.
///
/// @param device    The game's device.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader the device made from it, which keeps the patched one (DETAIL_GUID).
static void pixel_shader_made(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (!wsmod_land_patch_is_land(bytecode, size)) {
        return;
    }
    const size_t capacity = wsmod_land_patch_max_size(size);
    uint8_t* patched = malloc(capacity);
    if (!patched) {
        return;
    }
    uint32_t reads = 0;
    const size_t patched_size = wsmod_land_patch(bytecode, size, &g_detail, patched, capacity, &reads);
    ID3D11PixelShader* detail = nullptr;
    HRESULT hr = E_FAIL;
    if (patched_size) {
        hr = wsmod_d3d11_create_pixel_shader(device, patched, patched_size, &detail);
    }
    free(patched);
    if (FAILED(hr) || !detail) {
        // a variant with no layers has nothing to patch (patched_size 0); a shader the device refused is logged once
        if (patched_size && !atomic_exchange(&g_said_failed, true)) {
            wsmod_log("terrain_fine_detail: the device would not make a patched terrain shader (0x%08lx); that one "
                      "stays as it was", (unsigned long)hr);
        }
        return;
    }
    if (!wsmod_d3d11_mark_set_interface((ID3D11DeviceChild*)shader, &DETAIL_GUID, (IUnknown*)detail)) {
        WSMOD_RELEASE(detail);
        return;
    }
    WSMOD_RELEASE(detail); // the game's shader keeps it now
    if (!atomic_exchange(&g_said_patched, true)) {
        wsmod_log("terrain_fine_detail: drawing the game's terrain with detail (first shader: %u layer reads)", reads);
    }
}

/// The shader that pixel_shader_made kept on `bound`: read without any cache, so it can be asked on several
/// threads at once (it only reads the shader's private data). The game's shader keeps the reference, so the one
/// returned lives as long as `bound` does.
///
/// @param bound  The game's pixel shader.
/// @return The patched shader, without a reference of its own, or nullptr for none.
static ID3D11PixelShader* kept_detail(ID3D11PixelShader* bound) {
    IUnknown* detail = wsmod_d3d11_mark_interface((ID3D11DeviceChild*)bound, &DETAIL_GUID);
    return (ID3D11PixelShader*)detail;
}

/// The shader to draw with in place of `bound`, from what pixel_shader_made kept on it. The last shader's answer
/// is kept, as draws in a row mostly share one; only on the thread that renders.
///
/// @param bound  The game's pixel shader.
/// @return The patched shader, or nullptr for none.
static ID3D11PixelShader* detail_for(ID3D11PixelShader* bound) {
    IUnknown* detail = wsmod_d3d11_mark_interface_cached(&g_detail_cache, (ID3D11DeviceChild*)bound, &DETAIL_GUID);
    return (ID3D11PixelShader*)detail;
}

/// Before each of the game's draws: a terrain draw is made with the shader that has detail.
///
/// @param c  The game's immediate context (d3d11/hooks passes no other).
/// @return The patched shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? detail_for(bound) : nullptr;
    WSMOD_RELEASE(bound); // the context keeps it, and g_detail_cache holds a reference
    return detail;
}

/// Before each of the game's draws recorded on another thread (parallel_draws): a terrain draw is made with the
/// shader that has detail, as on the immediate context. Thread-safe: no cache.
///
/// @param c        The deferred context the draw is recorded on.
/// @param session  Not used.
/// @param draw     Not used.
/// @return The patched shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, [[maybe_unused]] void* session,
                                               [[maybe_unused]] const WSModD3D11Draw* draw) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? kept_detail(bound) : nullptr;
    WSMOD_RELEASE(bound); // the context keeps it
    return detail;
}

/// When the game makes its device: says so in the log.
///
/// @param device     Not used.
/// @param immediate  Not used.
static void device_made([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    wsmod_log("terrain_fine_detail: the game made its D3D11 device; waiting for its terrain shaders");
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .before_recorded_draw = before_recorded_draw,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [terrain_fine_detail] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModTerrainFineDetailOptions options;
    char error[160];
    if (!wsmod_terrain_fine_detail_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("terrain_fine_detail: [terrain_fine_detail] rejected, nothing changed (%s)", error);
        return;
    }
    g_detail.show = options.debug_show_detail;
    if (!wsmod_d3d11_listen("terrain_fine_detail", &LISTENER)) {
        return;
    }
    wsmod_log("terrain_fine_detail: on%s",
              options.debug_show_detail ? ", debug_show_detail (green: drawn with detail, red: how much)" : "");
}

const WSModFeature wsmod_terrain_fine_detail_feature = {
        .name = "terrain_fine_detail",
        .enabled_by_default = true,
        .description = WSMOD_TERRAIN_FINE_DETAIL_DESCRIPTION,
        .default_settings = WSMOD_TERRAIN_FINE_DETAIL_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_TERRAIN_FINE_DETAIL_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_TERRAIN_FINE_DETAIL_KEYS,
        .apply = apply,
    };
