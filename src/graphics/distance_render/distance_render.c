// distance_render.c - see distance_render.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "distance_render.h"

#include "far_land.h"
#include "haze_hook.h"
#include "land_ground.h"
#include "object_list.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/video_memory.h"
#include "../../platform/files.h"
#include "../../platform/game/loading_screen.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// The comment written above the [distance_render] line in a new settings.ini.
#define DESCRIPTION \
    "# No wall of haze: the land and the sea go on behind the view distance, roughly\n" \
    "# but in their colors, and the view distance is how far trees, buildings, and details are drawn. It looks best\n" \
    "# together with lod: without it that land is bare. Both need a graphics card with 5 GB of memory or more, and\n" \
    "# take about 450 MB of it\n"

#define OFF_SWITCH_PATH "wsmod\\distance_render_off"

/// The least memory of its own that a graphics card needs, in bytes: between a card sold with 4 GB and one with 6. In
/// Thayd at 3440x1440 the game takes 4.0 GB with all of WSMod on, the 450 MB of this and `lod` among them.
static constexpr uint64_t LEAST_VIDEO_MEMORY = 5ull << 30;

static WSModFileSwitch g_off_switch;
/// The first device's; nullptr before, once the game has made another, and on a card without the memory: then all is
/// the game's.
static ID3D11DeviceContext* g_context;
static bool g_land_known; ///< The far land's code is the build this knows, and all is there to draw it with.

/// Has the haze, the far land, and what stands on it as they are to be from the next frame on.
///
/// @param on    The feature is not switched off, and the player is in the world.
/// @param land  And there is land to be seen behind the view distance: ours, whole.
static void set(const bool on, const bool land) {
    wsmod_haze_hook_set(on, land);
    wsmod_far_land_set(land);
    // without the land the fade into the sky hides how things come and go
    wsmod_object_list_frame(land ? wsmod_world_scene() : nullptr);
}

/// At the end of each frame: looks for the off switch and whether the player is in the world, and has the land read.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    if (!g_context) {
        return;
    }
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("distance_render: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    const bool on = !g_off_switch.on && wsmod_world_player() != nullptr;
    if (on && g_land_known) {
        wsmod_map_squares_update(g_context, wsmod_world_scene());
        wsmod_land_ground_say();
    }
    else {
        wsmod_map_squares_pause();
    }
    set(on, wsmod_land_ground_ready());
}

/// Whether the loading screen is to wait for the far land. While it does the land is read, and put in, faster.
///
/// @return True if some of it is still to come.
static bool still_loading() {
    const WSModSquaresThere there = wsmod_map_squares_there();
    const bool loading = there.known && !there.all;
    if (loading) {
        wsmod_map_squares_hurry();
    }
    return loading;
}

/// Whether the graphics card has the memory for the far land and for what `lod` puts on it: those belong together, as
/// the land is bare without. Logged. If it cannot be told, it has.
///
/// @param context  The game's immediate context.
/// @return True if so.
static bool has_room(ID3D11DeviceContext* context) {
    constexpr double a_gb = 1024.0 * 1024.0 * 1024.0;
    const uint64_t memory = wsmod_d3d11_video_memory(context);
    const bool room = memory == 0 || memory >= LEAST_VIDEO_MEMORY;
    const char* remark = "";
    if (memory == 0) {
        remark = " (it does not say)";
    }
    else if (!room) {
        remark = ", too little: the distance stays the game's, and lod has nothing to draw on";
    }
    wsmod_log("distance_render: the graphics card has %.1f GB of memory of its own%s", (double)memory / a_gb, remark);
    return room;
}

/// When the game makes its device: what the far land is drawn with, if there is room. Without, the map is not read
/// either, which is all that `lod` goes by.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    if (!has_room(immediate)) {
        return;
    }
    g_land_known = g_land_known && wsmod_far_land_init(device, immediate);
    g_context = immediate;
}

/// When the game makes another device in place of the first: nothing is drawn with our shaders after this, so the haze
/// is the game's again too.
static void device_lost() {
    g_context = nullptr;
    set(false, false);
    wsmod_map_squares_pause(); // else the next loading screen waits for squares that nobody reads
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .before_present = before_present,
    };

/// Asks to be told about the game's device, and hooks the haze and the far land.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_scene_view_known()) {
        wsmod_log("distance_render: the scene's code is not the build this knows, nothing changed");
        return;
    }
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH);
    if (!wsmod_d3d11_listen("distance_render", &LISTENER) || !wsmod_haze_hook_install()) {
        return;
    }
    g_land_known = wsmod_land_ground_known() && wsmod_far_land_install() && wsmod_land_ground_read();
    (void)wsmod_object_list_install(); // else: as in the game
    if (g_land_known) {
        (void)wsmod_loading_screen_wait_for("distance_render", still_loading); // else the land comes up in the world
    }
    wsmod_log("distance_render: on, a thin haze%s",
              g_land_known ? ", and the world goes over into the far land" : ", the far land is the game's");
}

const WSModFeature wsmod_distance_render_feature = {
        .name = "distance_render",
        .enabled_by_default = true,
        .description = DESCRIPTION,
        .default_settings = "",
        .apply = apply,
    };
