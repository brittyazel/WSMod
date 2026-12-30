// sky_reflections.c - the hook on the function that draws the sky's cube map (see sky_reflections.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_reflections.h"

#include "cube_age.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// The function's start, up to its look at whether there is a cube map (which says where a sky has it).
static constexpr uint32_t DRAW_CUBE_RVA = 0x7cd580;
static constexpr uint8_t DRAW_CUBE_BYTES[] = {
        0x4c, 0x8b, 0xdc, 0x55, 0x53, 0x56, 0x57, 0x49, 0x8d, 0xab, 0xf8, 0xfc, 0xff, 0xff, 0x48, 0x81, 0xec, 0xe8,
        0x03, 0x00, 0x00, 0x48, 0x8b, 0x05, 0x14, 0x22, 0x44, 0x00, 0x48, 0x33, 0xc4, 0x48, 0x89, 0x85, 0x30, 0x02,
        0x00, 0x00, 0x48, 0x83, 0xb9, 0xa0, 0x19, 0x00, 0x00, 0x00,
    };
static constexpr size_t SKY_CUBE = 0x19a0;

/// FUN_1407cd580: draws a sky into its cube map, and makes the smaller levels.
///
/// @param sky        The sky.
/// @param view       The camera's view: from the world to the camera.
/// @param from_view  The other way.
typedef void DrawCube(uint8_t* sky, const void* view, const void* from_view);

static DrawCube draw_cube_detour;
static DrawCube* g_real_draw_cube;
static WSModCubeAge g_age;
static WSModFileSwitch g_off_switch;

/// Replacement for FUN_1407cd580 (see DrawCube), on the main thread: nothing while the last cube map is new enough.
///
/// @param sky        The sky.
/// @param view       The camera's view.
/// @param from_view  The other way.
static void draw_cube_detour(uint8_t* sky, const void* view, const void* from_view) {
    uint64_t cube;
    memcpy(&cube, sky + SKY_CUBE, sizeof cube);
    if (g_off_switch.on || wsmod_cube_age_due(&g_age, (uintptr_t)sky, cube, GetTickCount64())) {
        g_real_draw_cube(sky, view, from_view);
    }
}

/// Listener: a frame is finished. Looks at the switch.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "sky_reflections: off: the reflected sky is drawn in every frame",
                             "sky_reflections: on again");
}

static const WSModD3D11Listener LISTENER = {.before_present = before_present};

/// Checks the function's start, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches(DRAW_CUBE_RVA, DRAW_CUBE_BYTES, sizeof DRAW_CUBE_BYTES)) {
        wsmod_log("sky_reflections: the reflected sky's code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(DRAW_CUBE_RVA, (void*)draw_cube_detour, (void**)&g_real_draw_cube)) {
        wsmod_log("sky_reflections: hooking the reflected sky's code failed, nothing changed");
        return;
    }
    wsmod_log("sky_reflections: the reflected sky is drawn every %u ms, not in every frame",
              (unsigned)WSMOD_CUBE_MOST_AGE_MS);
    if (!wsmod_file_switch_init(&g_off_switch, "wsmod\\sky_reflections_off") ||
        !wsmod_d3d11_listen("sky_reflections", &LISTENER)) {
        wsmod_log("sky_reflections: the frames cannot be watched: it cannot be turned off while the game runs");
    }
}

const WSModFeature wsmod_sky_reflections_feature = {
        .name = "sky_reflections",
        .enabled_by_default = true,
        .description =
        "# Experimental, on by default. The game draws the sky that water and metal reflect anew in every frame,\n"
        "# though it hardly changes. This has it drawn ten times a second. While the game runs, creating the file\n"
        "# wsmod\\sky_reflections_off in the game folder turns it off, to compare (deleting it turns it back on).\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
