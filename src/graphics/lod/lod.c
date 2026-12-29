// lod.c - see lod.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lod.h"

#include "kinds.h"
#include "stand_in_drawing.h"
#include "stand_ins.h"

#include "../../core/job_system.h"
#include "../../platform/clock.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/far_view.h"
#include "../../platform/game/game_setting.h"
#include "../../platform/game/loading_screen.h"
#include "../../platform/game/map_sizes.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/object_arrival.h"
#include "../../platform/game/object_solid.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../platform/process.h"

#include <math.h>
#include <string.h>

#define DESCRIPTION \
    "# Trees, plants, rocks, buildings, and large props stand on the land behind the view distance too, as simple\n" \
    "# stand-ins that are made from the game's own files while a world loads. Only with distance_render on: the two\n" \
    "# look best together\n"

#define OFF_SWITCH_PATH "wsmod\\lod_off"

/// The game's settings for how far it is seen, in meters, and for the height of what is seen, in degrees.
static constexpr uint32_t VIEW_DISTANCE_RVA = 0xc46410;
static constexpr uint32_t FIELD_OF_VIEW_RVA = 0xc4de90;

static const WSModGameSetting* g_view_distance;
static const WSModGameSetting* g_field_of_view;
static WSModFileSwitch g_off_switch;
static bool g_can_draw; ///< All is there to draw with.

/// The stand-ins are made anew if a meter is so much higher or lower at the view distance than they were made for, as a
/// share, for so long: not while the player is still moving the slider.
static constexpr float ANOTHER_SIZE = 0.1f;
static constexpr uint64_t STAYS_MS = 1000;

/// How far away the last ones are, in meters, by the middle of each: most of the land is still there under them. It
/// fades into the sky from 1800 to 2048 m (far_view.hlsl), and an object that did the same would be a ghost for as long
/// as the player stands there.
static constexpr float FURTHEST_M = 1900.0f;
/// And the last landmarks. The squares they are on are there up to four and a half away, whichever way that is; a
/// little less, as a square goes by where an object is put and this by its middle.
static constexpr float LANDMARKS_M = 4.5f * WSMOD_SQUARE_M - 54.0f;

/// Draws the stand-ins, once the far land is drawn (see WSModFarDraw).
///
/// @param land  What they are drawn on.
static void draw(const WSModFarView* land) {
    static WSModStandInsDrawn drawn; // 2.5 MB, only the thread's that renders
    static WSModViewpoints views;
    if (!g_can_draw || g_off_switch.on) {
        return;
    }
    WSModStandInView view = {
            .far_m = FURTHEST_M, .landmark_m = LANDMARKS_M, .views = &views, .solid = wsmod_object_solid,
            .hidden = wsmod_scene_view_box_hidden, .scene = land->scene,
        };
    memcpy(view.middle, land->constants->middle, sizeof view.middle);
    memcpy(view.eye, land->constants->eye, sizeof view.eye);
    memcpy(view.to_clip, land->constants->to_clip, sizeof view.to_clip);
    wsmod_view_sides(view.to_clip, &view.sides);
    WSModViewpoint now = {.at_ms = wsmod_clock_ms(wsmod_clock_ticks())};
    for (size_t axis = 0; axis < 3; axis++) {
        now.middle[axis] = view.middle[axis];
        now.eye[axis] = view.middle[axis] + view.eye[axis];
    }
    wsmod_viewpoints_note(&views, &now);
    wsmod_stand_ins_choose(&view, &drawn);
    static bool said;
    if (drawn.left_out > 0 && !said) {
        said = true;
        wsmod_log("lod: more is in view than can be drawn: %zu objects are left out", drawn.left_out);
    }
    wsmod_stand_in_draw(land, &drawn);
}

/// How many pixels high a meter is at the view distance: there the stand-ins take over. By the player's settings: what
/// a scene has of them is not there while a world loads, when most stand-ins are made.
///
/// @param swap_chain  The game's.
/// @return So many, or 0 if that is not known.
static float pixels_a_meter(IDXGISwapChain* swap_chain) {
    constexpr float half_a_degree = 0.00872664626f; // in radians
    const float view_m = wsmod_game_setting_number(g_view_distance);
    const float half_field = wsmod_game_setting_number(g_field_of_view) * half_a_degree;
    DXGI_SWAP_CHAIN_DESC desc;
    if (!(view_m > 0.0f) || !(half_field > 0.0f && half_field < 1.5f) ||
        FAILED(IDXGISwapChain_GetDesc(swap_chain, &desc))) {
        return 0.0f;
    }
    return (float)desc.BufferDesc.Height / 2.0f / (tanf(half_field) * view_m);
}

/// Has the stand-ins made anew when they were made for another view distance, field of view, or screen.
///
/// @param now     How many pixels high a meter is at the view distance now; 0: that is not known.
/// @param now_ms  The time.
static void follow_settings(const float now, const uint64_t now_ms) {
    static uint32_t map; // which they were made for...
    static float made_for; // ...and with how many
    static float last;
    static uint64_t since_ms;
    const WSModSquaresThere there = wsmod_map_squares_there();
    if (!there.known || !(now > 0.0f)) {
        return;
    }
    if (there.map != map) {
        map = there.map;
        made_for = now;
    }
    if (now != last) {
        last = now;
        since_ms = now_ms;
    }
    const float share = now / made_for - 1.0f;
    if ((share > ANOTHER_SIZE || share < -ANOTHER_SIZE) && now_ms - since_ms >= STAYS_MS) {
        wsmod_log("lod: a meter is %.2f pixels high at the view distance now, not %.2f: the stand-ins are made anew",
                  (double)now, (double)made_for);
        made_for = now;
        wsmod_stand_ins_make_anew();
    }
}

/// At the end of each frame: looks for the off switch, and finishes kinds that were read.
///
/// @param swap_chain  The game's.
static void before_present(IDXGISwapChain* swap_chain) {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("lod: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    if (g_can_draw) {
        const float pixels = pixels_a_meter(swap_chain);
        wsmod_kinds_frame(pixels);
        follow_settings(pixels, GetTickCount64());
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
    wsmod_kinds_stop();
}

/// Whether the loading screen is to wait for the stand-ins. While it is up all threads work on them.
///
/// @return True if some are still to come.
static bool still_loading() {
    const WSModSquaresThere there = wsmod_map_squares_there();
    const bool drawing = g_can_draw && !g_off_switch.on;
    const bool loading = drawing && there.known && (!there.all || wsmod_kinds_loading());
    if (loading) {
        wsmod_map_squares_hurry();
    }
    return loading;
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
    g_view_distance = wsmod_game_setting(VIEW_DISTANCE_RVA, u"lod.viewDistance");
    g_field_of_view = wsmod_game_setting(FIELD_OF_VIEW_RVA, u"camera.fovY");
    if (!g_view_distance || !g_field_of_view) {
        wsmod_log("lod: the game's settings are not where this knows them: stand-ins are made for a view distance of "
            "600 m");
    }
    // as many of WSMod's threads as the other features have: one less than counted, for the main thread
    const uint32_t threads = wsmod_job_system_threads(true, 0, wsmod_process_logical_cpus());
    wsmod_map_squares_threads(threads - 1);
    if (!wsmod_d3d11_listen("lod", &LISTENER) || !wsmod_far_view_draw_on(draw)) {
        return;
    }
    (void)wsmod_loading_screen_wait_for("lod", still_loading); // else they come up in the world
    wsmod_log("lod: on, objects behind the view distance have stand-ins where distance_render draws the land");
}

const WSModFeature wsmod_lod_feature = {
        .name = "lod",
        .enabled_by_default = true,
        .description = DESCRIPTION,
        .default_settings = "",
        .apply = apply,
    };
