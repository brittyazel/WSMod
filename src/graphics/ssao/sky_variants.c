// sky_variants.c - keeping and making the odd variants (see sky_variants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_variants.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stdatomic.h>
#include <string.h>

// the odd variants, by variant, with a reference; made on any thread, used on the one that renders
static ID3D11PixelShader* _Atomic g_with_occlusion[WSMOD_SUN_VARIANTS];

// logged once, not every frame
static bool g_said_swapping;
static bool g_said_no_partner[WSMOD_SUN_VARIANTS];

/// Keeps an odd variant (with a reference) unless one is kept already; otherwise gives the reference back.
///
/// @param variant  Its LightSunSkyPS variant number.
/// @param shader   The shader; this takes over the caller's reference.
static void keep_with_occlusion(const int variant, ID3D11PixelShader* shader) {
    ID3D11PixelShader* none = nullptr;
    if (!atomic_compare_exchange_strong_explicit(&g_with_occlusion[variant], &none, shader, memory_order_acq_rel,
                                                 memory_order_acquire)) {
        ID3D11PixelShader_Release(shader);
    }
}

/// When the game makes an even LightSunSkyPS variant, makes its odd partner from the bytecode that follows it in the
/// game's copy of the .sho file: the next "DXBC" within 16 bytes, if it is readable and has the partner's checksum.
///
/// @param device    The game's device.
/// @param bytecode  The even variant's bytecode, in the game's copy of the .sho file.
/// @param size      Its size in bytes.
/// @param variant   Its variant number.
static void make_partner(ID3D11Device* device, const unsigned char* bytecode, const SIZE_T size, const int variant) {
    if (atomic_load_explicit(&g_with_occlusion[variant + 1], memory_order_acquire)) {
        return;
    }
    for (SIZE_T gap = 0; gap <= 16; gap += 4) {
        const unsigned char* next = bytecode + size + gap;
        if (!wsmod_memory_readable(next, 32) || memcmp(next, "DXBC", 4) != 0) {
            continue;
        }
        uint32_t next_size = 0;
        memcpy(&next_size, next + 24, sizeof next_size);
        if (next_size < 32 || next_size > 1u << 20 || !wsmod_memory_readable(next, next_size)) {
            return;
        }
        const WSModLightingShader partner = wsmod_lighting_shader(next, next_size);
        if (partner.variant != variant + 1) {
            return;
        }
        ID3D11PixelShader* shader = nullptr;
        if (SUCCEEDED(wsmod_d3d11_create_pixel_shader(device, next, next_size, &shader)) && shader) {
            keep_with_occlusion(variant + 1, shader);
        }
        return;
    }
}

/// An odd one is kept as it is.
void wsmod_sky_variants_made(ID3D11Device* device, const void* bytecode, const SIZE_T size, const int variant,
                             ID3D11PixelShader* shader) {
    if (variant % 2 == 1) {
        ID3D11PixelShader_AddRef(shader);
        keep_with_occlusion(variant, shader);
    }
    else {
        make_partner(device, bytecode, size, variant);
    }
}

/// From g_with_occlusion.
ID3D11PixelShader* wsmod_sky_variants_partner(const int variant) {
    ID3D11PixelShader* partner = atomic_load_explicit(&g_with_occlusion[variant + 1], memory_order_acquire);
    if (!partner && !g_said_no_partner[variant]) {
        g_said_no_partner[variant] = true;
        wsmod_log("ssao: the game drew LightSunSkyPS variant %d, which leaves out ambient occlusion, and variant %d "
                  "is not there to draw it with; those parts stay without it", variant, variant + 1);
    }
    else if (partner && !g_said_swapping) {
        g_said_swapping = true;
        wsmod_log("ssao: drawing the game's sky light with its ambient-occlusion variant where it had left it out "
                  "(first: %d for %d)", variant + 1, variant);
    }
    return partner;
}
