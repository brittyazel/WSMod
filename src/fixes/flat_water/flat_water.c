// flat_water.c - see flat_water.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "flat_water.h"

#include "water_patch.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <stdlib.h>

/// Before the game has a pixel shader made (see WSModD3D11Listener): one of the water's is made from other code.
///
/// @param bytecode  What the game makes it from.
/// @param size      Its size in bytes.
/// @param changed   Receives the size of what it is to be made from.
/// @return That, or nullptr to leave it as it is.
static void* change_pixel_shader(const void* bytecode, const SIZE_T size, SIZE_T* changed) {
    static atomic_bool said;
    if (!wsmod_water_patch_needed(bytecode, size)) {
        return nullptr;
    }
    const size_t capacity = size + WSMOD_WATER_PATCH_BYTES;
    uint8_t* patched = malloc(capacity);
    *changed = patched ? wsmod_water_patch(bytecode, size, patched, capacity) : 0;
    if (*changed == 0) {
        free(patched);
        return nullptr;
    }
    if (!atomic_exchange(&said, true)) {
        wsmod_log("flat_water: the game's water is flat where it has no waves, not black");
    }
    return patched;
}

static const WSModD3D11Listener LISTENER = {.change_pixel_shader = change_pixel_shader};

/// Asks to be told about the game's shaders.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (wsmod_d3d11_listen("flat_water", &LISTENER)) {
        // else it says why
        wsmod_log("flat_water: the game's water shaders are mended as it has them made");
    }
}

const WSModFeature wsmod_flat_water_feature = {
        .name = "flat_water",
        .enabled_by_default = true,
        .description =
        "# On by default. Where water has no waves the game drew it black, far out at sea for one: its white haze\n"
        "# mostly hid that. This has it drawn as flat water.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
