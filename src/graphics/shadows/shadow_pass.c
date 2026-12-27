// shadow_pass.c - what is done before and after the pass, and in the frames between (see shadow_pass.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_pass.h"

#include "near_casters.h"
#include "near_draws.h"
#include "near_maps.h"
#include "shadow_switch.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/pass_run.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"

#include <string.h>

static bool g_has_device;
/// Only what is around the player is being rendered, in a frame that uses the game's map again.
static bool g_around;
static WSModNearPlace g_characters; ///< Where the characters' map lies for the pass being split.

/// Draws what is left of the pass, the characters of the other map taken out, into the scenery map.
///
/// @param queue    The render queue.
/// @param pass     The pass.
/// @param mask     Which items are drawn.
/// @param to_clip  The scene's matrix from the world to the light's clip space.
static void draw_scenery(void* queue, const int32_t pass, const uint32_t mask, const float to_clip[4][4]) {
    // with no model in the pass nothing around the player casts a shadow
    wsmod_near_maps_forget(WSMOD_NEAR_SCENERY);
    uint8_t* renderer = wsmod_near_casters_renderer();
    WSModNearPlace place;
    if (!renderer || !wsmod_near_maps_place(WSMOD_NEAR_SCENERY, to_clip, g_around, &place)) {
        return;
    }
    wsmod_near_draws_run(WSMOD_NEAR_SCENERY, &place.close_up, renderer, queue, pass, mask);
    constexpr float everywhere[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    wsmod_near_maps_drawn(WSMOD_NEAR_SCENERY, &place, everywhere);
}

/// Before the world's shadow map's pass: takes the characters around the player out of it, if the filter that reads
/// their own map works. When only what is around the player is rendered, the rest goes into the scenery map: the game's
/// stays as it is.
///
/// @param queue  The render queue.
/// @param pass   The pass: its list is the queue's head for it.
/// @param mask   Which items are drawn.
/// @return Whether the rest of the pass is drawn.
static bool before_pass(void* queue, const int32_t pass, const uint32_t mask) {
    const bool draw_rest = !g_around;
    wsmod_near_casters_clear();
    const uint8_t* scene = wsmod_world_scene();
    if (!g_has_device || !scene || (!g_around && !wsmod_scene_view_shadow_camera(scene))) {
        return draw_rest;
    }
    float to_clip[4][4];
    memcpy(to_clip, scene + WSMOD_SCENE_TO_CLIP, sizeof to_clip);
    if (!g_around) {
        wsmod_near_maps_games_placed(to_clip);
    }
    if (wsmod_shadow_switch_off() || !wsmod_shadow_filter_works() || !wsmod_near_maps_ready()) {
        return draw_rest;
    }
    const bool placed = wsmod_near_maps_place(WSMOD_NEAR_CHARACTERS, to_clip, g_around, &g_characters);
    if (placed) {
        wsmod_near_casters_list(scene, to_clip, &g_characters.close_up, g_around);
        wsmod_near_casters_take((uint8_t* const*)queue + pass, mask, g_around);
    }
    if (!g_around) {
        wsmod_near_casters_in(WSMOD_SINKING_GAMES);
    }
    else if (placed) {
        draw_scenery(queue, pass, mask, to_clip);
        wsmod_near_casters_in(WSMOD_SINKING_SCENERY);
    }
    return draw_rest;
}

/// After the pass: the characters drawn, and its list made what it was. With none to draw their map holds what it did:
/// when only what is around the player is rendered, the last frame's.
///
/// @param queue  The render queue.
/// @param pass   The pass.
/// @param mask   Which items are drawn.
static void after_pass(void* queue, const int32_t pass, const uint32_t mask) {
    uint8_t** head = (uint8_t**)queue + pass;
    if (!wsmod_near_casters_only(head)) {
        return;
    }
    wsmod_near_draws_run(WSMOD_NEAR_CHARACTERS, &g_characters.close_up, wsmod_near_casters_renderer(), queue, pass,
                         mask);
    wsmod_near_casters_put_back(head);
    wsmod_near_maps_drawn(WSMOD_NEAR_CHARACTERS, &g_characters, wsmod_near_casters_used());
}

/// Before a frame that uses the game's map again: what is around the player is rendered, if the map can be kept
/// from the game's clear and the filter reads ours. (Whether there are characters or not: the scenery needs none.)
///
/// @param scene    Unused.
/// @param at       Receives where the player is.
/// @param reach_m  Receives half the scenery map's width.
/// @return False to leave our maps as they were last drawn.
static bool around_begins([[maybe_unused]] const uint8_t* scene, float at[3], float* reach_m) {
    if (!g_has_device || wsmod_shadow_switch_off() || !wsmod_shadow_filter_works() || wsmod_near_maps_broken() ||
        !wsmod_near_maps_games_known() || !wsmod_d3d11_clear_depth_hooked() || !wsmod_world_player_place(at)) {
        return false;
    }
    *reach_m = wsmod_near_maps_kind(WSMOD_NEAR_SCENERY)->size_m * 0.5f;
    g_around = true;
    return true;
}

/// After it.
static void around_ends() {
    g_around = false;
}

/// Checks the scene's code, then asks to split the pass (which checks the runner's).
void wsmod_shadow_pass_install() {
    if (!wsmod_scene_view_known()) {
        wsmod_log("shadows: the scene's code is not the build this knows; the characters stay in the game's map");
        return;
    }
    const WSModShadowPassSplit split = {.before = before_pass, .after = after_pass};
    if (!wsmod_scene_view_watch_shadows(wsmod_near_maps_games_starts) || !wsmod_pass_run_split_shadows(&split)) {
        wsmod_log("shadows: the shadow map's pass cannot be split; the characters stay in the game's map");
        return;
    }
    const WSModShadowAroundRender render = {.begins = around_begins, .ends = around_ends};
    if (!wsmod_scene_view_render_around(&render)) {
        wsmod_log("shadows: the characters' shadows are drawn only as often as the map");
    }
}

/// Passed on.
void wsmod_shadow_pass_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_has_device = true;
    wsmod_near_maps_device_made(device);
    wsmod_near_draws_device_made(device, immediate);
}

/// Nothing is drawn around the player from now on: the listeners are told no more, so the map's clear would not be left
/// out.
void wsmod_shadow_pass_device_lost() {
    g_has_device = false;
    wsmod_near_maps_device_lost();
}

/// g_around.
bool wsmod_shadow_pass_around() {
    return g_around;
}

/// Both maps' lookups, with how far something has sunk.
WSModShadowFilterMaps wsmod_shadow_pass_maps() {
    WSModShadowFilterMaps maps = {
            .characters = wsmod_near_maps_lookup(WSMOD_NEAR_CHARACTERS),
            .scenery = wsmod_near_maps_lookup(WSMOD_NEAR_SCENERY),
            .sunk_m = wsmod_near_casters_sunk(WSMOD_SINKING_GAMES),
        };
    maps.scenery.sunk_m = maps.scenery.view ? wsmod_near_casters_sunk(WSMOD_SINKING_SCENERY) : 0.0f;
    return maps;
}
