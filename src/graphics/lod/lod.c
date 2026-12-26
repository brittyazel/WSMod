// lod.c - see lod.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lod.h"

#include "stand_in_drawing.h"
#include "stand_ins.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/far_view.h"
#include "../../platform/game/loading_screen.h"
#include "../../platform/game/map_sizes.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/object_solid.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"

#include <string.h>

#define DESCRIPTION \
    "# Off by default: an experiment, and only with distance_render on. Trees stand on the land behind the view\n" \
    "# distance too, as simple pictures that are made from the game's own files while a world loads\n"

#define OFF_SWITCH_PATH "wsmod\\lod_off"

static WSModFileSwitch g_off_switch;
static bool g_can_draw; ///< All is there to draw with.

/// Draws the stand-ins, once the far land is drawn (see WSModFarDraw).
///
/// @param land  What they are drawn on.
static void draw(const WSModFarView* land) {
    static WSModStandInDrawn drawn[WSMOD_MOST_STAND_INS]; // only the thread's that renders
    if (!g_can_draw || g_off_switch.on) {
        return;
    }
    WSModStandInView view = {
            .far_m = WSMOD_LAND_END_M, .solid = wsmod_object_solid, .hidden = wsmod_scene_view_box_hidden,
            .scene = land->scene,
        };
    memcpy(view.middle, land->constants->middle, sizeof view.middle);
    memcpy(view.eye, land->constants->eye, sizeof view.eye);
    memcpy(view.to_clip, land->constants->to_clip, sizeof view.to_clip);
    const size_t count = wsmod_stand_ins_choose(&view, drawn);
    if (count > 0) {
        wsmod_stand_in_draw(land, drawn, count);
    }
}

/// At the end of each frame: looks for the off switch, and makes the pictures of a kind that was read.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("lod: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    if (g_can_draw) {
        wsmod_stand_ins_frame();
    }
}

/// When the game makes its device: what the stand-ins are drawn with.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, [[maybe_unused]] ID3D11DeviceContext* immediate) {
    g_can_draw = wsmod_stand_in_drawing_init(device);
}

/// When the game makes another device in place of the first: nothing is drawn after this.
static void device_lost() {
    g_can_draw = false;
}

/// Whether the loading screen is to wait for the stand-ins.
///
/// @return True if some are still to come.
static bool still_loading() {
    const WSModSquaresThere there = wsmod_map_squares_there();
    return g_can_draw && !g_off_switch.on && there.known && (!there.all || wsmod_stand_ins_loading());
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .before_present = before_present,
    };

/// Asks for the map's squares, and to draw on the far land.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH); // else: never there
    if (!wsmod_stand_ins_read()) {
        wsmod_log("lod: the code that reads the game's files is not the build this knows: there are no stand-ins");
        return;
    }
    if (!wsmod_d3d11_listen("lod", &LISTENER) || !wsmod_far_view_draw_on(draw)) {
        return;
    }
    (void)wsmod_loading_screen_wait_for("lod", still_loading); // else they come up in the world
    wsmod_log("lod: on, objects behind the view distance have stand-ins where distance_render draws the land");
}

const WSModFeature wsmod_lod_feature = {
        .name = "lod",
        .enabled_by_default = false,
        .description = DESCRIPTION,
        .default_settings = "",
        .apply = apply,
    };
