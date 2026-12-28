// unseen_characters.c - the hooks that leave out unseen characters (see unseen_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "unseen_characters.h"

#include "model_set.h"

#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/view_sides.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

static constexpr uint32_t QUEUE_POSE_RVA = 0x2f64d0;
static constexpr uint8_t QUEUE_POSE_BYTES[] = {
        0x48, 0x83, 0xb9, 0xc0, 0x04, 0x00, 0x00, 0x00, 0x75, 0x5e, 0x4c, 0x8b, 0x89, 0x58, 0x01, 0x00,
    };
/// The two places the queueing by distance (FUN_140356a30) queues a character: `call [r8 + 0x128]`.
static constexpr uint32_t DISTANCE_CALL_RVAS[] = {0x356b15, 0x356e29};
static constexpr uint8_t DISTANCE_CALL_BYTES[] = {0x41, 0xff, 0x90, 0x28, 0x01, 0x00, 0x00};
static constexpr size_t DISTANCE_CALLS = sizeof DISTANCE_CALL_RVAS / sizeof DISTANCE_CALL_RVAS[0];

/// FUN_1402f64d0: puts a model on, or takes it off, its scene's list of models to work out poses for.
///
/// @param model  The model.
/// @param on     Nonzero to put it on.
typedef void QueuePose(uint8_t* model, int32_t on);

static QueuePose queue_pose_detour;
static QueuePose* g_real_queue_pose;

/// How much larger than its body a character is taken to be, but for what shadow_reach adds.
static constexpr float MARGIN_M = WSMOD_CHARACTER_REACH_M - WSMOD_SHADOW_REACH_MARGIN_M;

/// Where the queueing by distance's two calls return to.
static uintptr_t g_distance_returns[DISTANCE_CALLS];
static WSModFileSwitch g_off_switch;
static atomic_bool g_on; ///< Installed, and not switched off: read by the camera's list job, which needs no shadow map.
/// Characters are left out of the shadow map being drawn, and of the queueing by distance after it: set as the render
/// starts, cleared by the off switch; read by the render's job and the queueing.
static atomic_bool g_leaving_out;
/// The models left out at the last shadow render: filled by the job while the main thread waits for it in the
/// render, read by the next frame's queueing.
static WSModModelSet g_unseen;

static uint64_t g_renders; ///< Shadow renders since the last log (main thread).
static atomic_ullong g_listed; ///< Characters the shadow map's list had...
static atomic_ullong g_dropped; ///< ...of them, taken off.
static atomic_ullong g_not_queued; ///< Queueings by distance left out.
static uint64_t g_frames; ///< Frames since the last log (main thread).
static atomic_ullong g_camera_listed; ///< Characters the camera's list had...
static atomic_ullong g_beside; ///< ...of them, taken off for being beside the view.

/// As the world's shadow map is about to be rendered: forgets the models left out before, and decides whether the list
/// job leaves characters out. In a frame that uses the last map again they stay remembered: none is listed for it.
///
/// @param rendered  Whether the map is rendered in this frame.
static void shadow_render_starts(const bool rendered) {
    g_frames++;
    if (!rendered) {
        return;
    }
    wsmod_model_set_clear(&g_unseen);
    const bool leaving_out = !g_off_switch.on;
    if (leaving_out) {
        g_renders++;
    }
    atomic_store_explicit(&g_leaving_out, leaving_out, memory_order_relaxed); // the job starts after it
}

/// Decides about one character on the shadow map's list: left out when its shadow cannot show, and its model remembered
/// (one that does not fit stays).
///
/// @param context    What the shadow map is drawn for (a WSModShadowCamera).
/// @param character  The character.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True to leave it out.
static bool leave_out(void* context, uint8_t* character, const float min[3], const float max[3]) {
    const WSModShadowCamera* camera = context;
    if (wsmod_shadow_reach_may_show(camera, min, max)) {
        return false;
    }
    const void* model;
    memcpy(&model, character + WSMOD_CHARACTER_MODEL, sizeof model);
    return wsmod_model_set_add(&g_unseen, model);
}

/// Decides about one character on the camera's list: left out when it is beside the view.
///
/// @param context    The view's sides (a WSModViewSides).
/// @param character  Unused.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True to leave it out.
static bool is_beside(void* context, [[maybe_unused]] uint8_t* character, const float min[3], const float max[3]) {
    const WSModViewSides* sides = context;
    return wsmod_view_box_outside(sides, min, max);
}

/// Takes the characters beside the camera's view off its list. The view is told by the scene's matrix to clip space:
/// its planes are narrowed to the doorway while the camera is in a room.
///
/// @param scene  The world's scene, drawing for the camera.
static void leave_out_beside(uint8_t* scene) {
    float place_to_clip[4][4]; // a column for each of x, y, z and w; the sides want a row
    float to_clip[4][4];
    memcpy(place_to_clip, scene + WSMOD_SCENE_TO_CLIP, sizeof place_to_clip);
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            to_clip[row][column] = place_to_clip[column][row];
        }
    }
    WSModViewSides sides;
    wsmod_view_sides(to_clip, &sides);
    const WSModCharactersLeftOut result =
            wsmod_character_list_filter(scene, WSMOD_CHARACTER_REACH_M, is_beside, &sides);
    atomic_fetch_add_explicit(&g_camera_listed, result.listed, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_beside, result.left_out, memory_order_relaxed);
}

/// Once a view's characters are listed: takes the unseen ones off the camera's list, or the shadow map's.
///
/// @param scene  The scene.
static void characters_listed(uint8_t* scene) {
    if (wsmod_scene_view_is_camera(scene)) {
        if (atomic_load_explicit(&g_on, memory_order_relaxed)) {
            leave_out_beside(scene);
        }
        return;
    }
    const WSModShadowCamera* shadow_camera = wsmod_scene_view_shadow_camera(scene);
    if (!shadow_camera || !atomic_load_explicit(&g_leaving_out, memory_order_relaxed)) {
        return;
    }
    WSModShadowCamera camera = *shadow_camera;
    const WSModCharactersLeftOut result = wsmod_character_list_filter(scene, MARGIN_M, leave_out, &camera);
    atomic_fetch_add_explicit(&g_listed, result.listed, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_dropped, result.left_out, memory_order_relaxed);
}

/// Replacement for FUN_1402f64d0 (see QueuePose): a character left out at the last shadow render is not queued by
/// distance. Every other queueing is the game's, so one listed for a view is always queued.
///
/// @param model  The model.
/// @param on     Nonzero to put it on.
static void queue_pose_detour(uint8_t* model, const int32_t on) {
    const uintptr_t returns_to = (uintptr_t)__builtin_return_address(0);
    const bool by_distance = returns_to == g_distance_returns[0] || returns_to == g_distance_returns[1];
    if (by_distance && on != 0 && atomic_load_explicit(&g_leaving_out, memory_order_relaxed) &&
        wsmod_model_set_find(&g_unseen, model)) {
        atomic_fetch_add_explicit(&g_not_queued, 1, memory_order_relaxed);
        return;
    }
    g_real_queue_pose(model, on);
}

/// Checks the bytes, hooks the queueing (which leaves nothing out until the list does), then watches the shadow map's
/// render and the list: without either, nothing is left out.
void wsmod_unseen_characters_install() {
    bool known = wsmod_scene_view_known() &&
        wsmod_game_image_matches(QUEUE_POSE_RVA, QUEUE_POSE_BYTES, sizeof QUEUE_POSE_BYTES);
    for (size_t i = 0; i < DISTANCE_CALLS; i++) {
        const uint32_t call = DISTANCE_CALL_RVAS[i];
        known = known && wsmod_game_image_matches(call, DISTANCE_CALL_BYTES, sizeof DISTANCE_CALL_BYTES);
        g_distance_returns[i] = wsmod_game_image_base() + call + sizeof DISTANCE_CALL_BYTES;
    }
    if (!known) {
        wsmod_log("pose_cull: skip_unseen: the scene's code is not the build this knows, no pose left out");
        return;
    }
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_unseen_off");
    if (!wsmod_hook_install(QUEUE_POSE_RVA, (void*)queue_pose_detour, (void**)&g_real_queue_pose)) {
        wsmod_log("pose_cull: skip_unseen: hook failed, no pose left out");
        return;
    }
    if (!wsmod_scene_view_watch_shadows(shadow_render_starts) ||
        !wsmod_scene_view_watch_characters(characters_listed)) {
        wsmod_log("pose_cull: skip_unseen: the shadow map cannot be watched, no pose left out");
        return;
    }
    atomic_store_explicit(&g_on, true, memory_order_relaxed);
    wsmod_log("pose_cull: skip_unseen: characters out of view whose shadows are too are left out of the shadow "
              "map and of the poses, and those beside the camera's view out of what it draws");
}

/// Turned off, no pose is left out from now on, whether or not another shadow map is rendered.
void wsmod_unseen_characters_look_at_switch(const uint64_t now_ms) {
    if (!wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        return;
    }
    wsmod_log("pose_cull: skip_unseen %s", g_off_switch.on ? "off (every character's pose worked out)" : "on again");
    atomic_store_explicit(&g_on, !g_off_switch.on, memory_order_relaxed);
    if (g_off_switch.on) {
        atomic_store_explicit(&g_leaving_out, false, memory_order_relaxed);
    }
}

/// Per shadow render; nothing before the first.
void wsmod_unseen_characters_log() {
    const uint64_t listed = atomic_exchange_explicit(&g_listed, 0, memory_order_relaxed);
    const uint64_t dropped = atomic_exchange_explicit(&g_dropped, 0, memory_order_relaxed);
    const uint64_t not_queued = atomic_exchange_explicit(&g_not_queued, 0, memory_order_relaxed);
    if (g_renders > 0) {
        const double renders = (double)g_renders;
        wsmod_log("pose_cull: skip_unseen: per map drawn (%llu): %.1f characters in the shadow map's reach, "
                  "%.1f left out of it; %.1f not queued by distance", (unsigned long long)g_renders,
                  (double)listed / renders, (double)dropped / renders, (double)not_queued / renders);
    }
    g_renders = 0;
    const uint64_t camera_listed = atomic_exchange_explicit(&g_camera_listed, 0, memory_order_relaxed);
    const uint64_t beside = atomic_exchange_explicit(&g_beside, 0, memory_order_relaxed);
    if (g_frames > 0) {
        const double frames = (double)g_frames;
        wsmod_log("pose_cull: skip_unseen: per frame (%llu): %.1f characters listed for the camera, %.1f left out as "
                  "they are beside its view", (unsigned long long)g_frames, (double)camera_listed / frames,
                  (double)beside / frames);
    }
    g_frames = 0;
}
