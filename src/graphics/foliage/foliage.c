// foliage.c - the feature and its hook on each frame's update of the plants (see foliage.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "foliage.h"

#include "density_tune.h"
#include "kept_sets.h"
#include "options.h"
#include "raised_grass.h"
#include "square_limits.h"
#include "square_log.h"
#include "wall_guard.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

static constexpr uint32_t UPDATE_AREA_RVA = 0x355bf0;
#define UPDATE_AREA_START "48 83 EC 38 8B 81 80 00 00 00 4C 8B C1 A8 01 0F 84 41 01 00 00"

/// FUN_140355bf0: works out from the camera which squares of a scene have plants, and sets them if they changed (main
/// thread, each frame).
///
/// @param scene  The scene.
/// @return An HRESULT.
typedef uint64_t UpdateArea(uint8_t* scene);

static UpdateArea update_area_detour;
static UpdateArea* g_real_update_area;
static WSModFoliageOptions g_options;

/// Replacement for FUN_140355bf0 (see UpdateArea): the off switch, the density and the log first, then the game's.
///
/// @param scene  The scene, passed through.
/// @return What the game's returned.
static uint64_t update_area_detour(uint8_t* scene) {
    const uint64_t now_ms = GetTickCount64();
    const uint32_t density_percent = g_options.debug_tune ? wsmod_density_tune(now_ms, g_options.density_percent)
                                                          : g_options.density_percent;
    wsmod_square_limits_frame(scene, now_ms, density_percent);
    wsmod_raised_grass_frame(wsmod_square_limits_raised());
    wsmod_wall_guard_frame(wsmod_square_limits_raised(), now_ms, g_options.debug_log_squares);
    if (g_options.debug_log_squares) {
        wsmod_square_log_frame(now_ms);
    }
    return g_real_update_area(scene);
}

/// Hooks the start of a square's job, for what keeps the game's number (without it the density stays the game's and
/// only the limits are raised), writes the numbers, then hooks the update; without that hook the numbers stay and the
/// off switch is only read at start-up.
///
/// @param settings  The [foliage] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_foliage_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("foliage: [foliage] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_kept_sets_start()) {
        g_options.density_percent = WSMOD_FOLIAGE_MIN_DENSITY_PERCENT;
        g_options.debug_tune = false;
    }
    if (!wsmod_square_limits_start(g_options.density_percent)) {
        return;
    }
    if (!wsmod_game_image_matches_pattern(UPDATE_AREA_RVA, UPDATE_AREA_START) ||
        !wsmod_hook_install(UPDATE_AREA_RVA, (void*)update_area_detour, (void**)&g_real_update_area)) {
        wsmod_log("foliage: the plants' update cannot be hooked: foliage_off is only read when the game starts");
        return;
    }
    wsmod_raised_grass_start();
    wsmod_wall_guard_start();
    if (g_options.debug_log_squares) {
        wsmod_square_log_start();
    }
}

const WSModFeature wsmod_foliage_feature = {
        .name = "foliage",
        .enabled_by_default = true,
        .description = WSMOD_FOLIAGE_DESCRIPTION,
        .default_settings = WSMOD_FOLIAGE_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_FOLIAGE_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_FOLIAGE_KEYS,
        .apply = apply,
    };
