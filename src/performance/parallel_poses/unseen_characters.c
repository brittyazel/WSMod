// unseen_characters.c - the hooks that leave out unseen characters' poses (see unseen_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "unseen_characters.h"

#include "model_set.h"
#include "shadow_casters.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <math.h>
#include <stdatomic.h>
#include <string.h>

static constexpr uint32_t SHADOW_RENDER_RVA = 0x36f190;
static constexpr uint8_t SHADOW_RENDER_BYTES[] = {
        0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x55, 0x56, 0x57, 0x48, 0x8d, 0xa8, 0xf8, 0xfd, 0xff,
        0xff, 0x48, 0x81, 0xec, 0xf0, 0x02, 0x00, 0x00,
    };
static constexpr uint32_t LIST_CHARACTERS_RVA = 0x35b0e0;
static constexpr uint8_t LIST_CHARACTERS_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48,
        0x83, 0xec, 0x60, 0x4c, 0x8d, 0xb1, 0xa8, 0x14, 0x00, 0x00,
    };
static constexpr uint32_t QUEUE_POSE_RVA = 0x2f64d0;
static constexpr uint8_t QUEUE_POSE_BYTES[] = {
        0x48, 0x83, 0xb9, 0xc0, 0x04, 0x00, 0x00, 0x00, 0x75, 0x5e, 0x4c, 0x8b, 0x89, 0x58, 0x01, 0x00,
    };
/// The two places the queueing by distance (FUN_140356a30) queues a character: `call [r8 + 0x128]`.
static constexpr uint32_t DISTANCE_CALL_RVAS[] = {0x356b15, 0x356e29};
static constexpr uint8_t DISTANCE_CALL_BYTES[] = {0x41, 0xff, 0x90, 0x28, 0x01, 0x00, 0x00};
static constexpr size_t DISTANCE_CALLS = sizeof DISTANCE_CALL_RVAS / sizeof DISTANCE_CALL_RVAS[0];

/// The game's direction to the sun (three floats, a unit vector), set as the game starts and never changed.
static constexpr uint32_t TO_SUN_RVA = 0xc7ac50;
/// The scene's frustum planes, its model scene and the kind of view being drawn (2: the shadow map's).
static constexpr size_t SCENE_PLANES = 0x690;
static constexpr size_t SCENE_MODELS = 0x28;
static constexpr size_t SCENE_VIEW = 0x1818;
static constexpr int32_t SHADOW_VIEW = 2;

/// FUN_14036f190: renders the shadow map for the camera the scene was just set to.
///
/// @param scene       The scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
/// @return An HRESULT.
typedef uint64_t ShadowRender(uint8_t* scene, const float* view, const float* inverse, const float* projection);

/// FUN_14035b0e0: a job (one thread at a time) that lists the characters in the view being drawn. The game's function
/// reads only the scene; the job system's other arguments are handed on as they came.
///
/// @param scene       The scene.
/// @param parameters  The job's parameters.
/// @param index       Which of the job's shares.
/// @param passed_on   Handed on as it came.
typedef void ListCharacters(uint8_t* scene, void* parameters, uint64_t index, void* passed_on);

/// FUN_1402f64d0: puts a model on, or takes it off, its scene's list of models to work out poses for.
///
/// @param model  The model.
/// @param on     Nonzero to put it on.
typedef void QueuePose(uint8_t* model, int32_t on);

static ShadowRender shadow_render_detour;
static ListCharacters list_characters_detour;
static QueuePose queue_pose_detour;
static ShadowRender* g_real_shadow_render;
static ListCharacters* g_real_list_characters;
static QueuePose* g_real_queue_pose;

/// Where the queueing by distance's two calls return to.
static uintptr_t g_distance_returns[DISTANCE_CALLS];
static WSModFileSwitch g_off_switch;
static const uint8_t* g_world_models; ///< The world's model scene (main thread).

// one shadow render's camera, written by the main thread before g_active_scene, read by the job after it
static float g_planes[6][4];
static float g_from_sun[3];
static atomic_uintptr_t g_active_scene; ///< The scene while its shadow map renders; 0 otherwise.
/// The models left out at the last shadow render: filled by the job while the main thread waits for it in the
/// render, read by the next frame's queueing.
static WSModModelSet g_unseen;

static uint64_t g_renders; ///< Shadow renders since the last log (main thread).
static atomic_ullong g_listed; ///< Characters the shadow map's list had...
static atomic_ullong g_dropped; ///< ...of them, taken off.
static atomic_ullong g_not_queued; ///< Queueings by distance left out.

/// Reads the direction the light travels.
///
/// @param from_sun  Receives it.
/// @return False if it is not a unit vector pointing down (not set yet).
static bool read_sun(float from_sun[3]) {
    const float* to_sun = wsmod_game_image_rva_to_ptr(TO_SUN_RVA, 3 * sizeof(float));
    if (!to_sun) {
        return false;
    }
    float squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        from_sun[axis] = -to_sun[axis];
        squared += to_sun[axis] * to_sun[axis];
    }
    return fabsf(squared - 1.0f) < 0.01f && from_sun[1] < -0.1f;
}

/// Replacement for FUN_14036f190 (see ShadowRender). For the world's scene: forgets the models left out before, and
/// opens the window in which the list job leaves characters out, with the camera's planes (the render replaces them
/// with the light's).
///
/// @param scene       The scene.
/// @param view        The camera's view matrix.
/// @param inverse     Its inverse.
/// @param projection  Its projection.
/// @return What the game's function returns.
static uint64_t shadow_render_detour(uint8_t* scene, const float* view, const float* inverse,
                                     const float* projection) {
    const uint8_t* models;
    memcpy(&models, scene + SCENE_MODELS, sizeof models);
    if (!g_world_models || models != g_world_models) {
        return g_real_shadow_render(scene, view, inverse, projection);
    }
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("parallel_poses: skip_unseen %s", g_off_switch.on ? "off (every character's pose worked out)"
                                                                    : "on again");
    }
    wsmod_model_set_clear(&g_unseen);
    if (g_off_switch.on || !read_sun(g_from_sun)) {
        return g_real_shadow_render(scene, view, inverse, projection);
    }
    g_renders++;
    memcpy(g_planes, scene + SCENE_PLANES, sizeof g_planes);
    atomic_store_explicit(&g_active_scene, (uintptr_t)scene, memory_order_release);
    const uint64_t result = g_real_shadow_render(scene, view, inverse, projection);
    atomic_store_explicit(&g_active_scene, 0, memory_order_release); // it has waited for its jobs
    return result;
}

/// Replacement for FUN_14035b0e0 (see ListCharacters): once the shadow map's list is built, takes the unseen
/// characters off it. The job that queues and draws the list waits for this one.
///
/// @param scene       The scene.
/// @param parameters  The job's parameters.
/// @param index       Which of the job's shares.
/// @param passed_on   Handed on as it came.
static void list_characters_detour(uint8_t* scene, void* parameters, const uint64_t index, void* passed_on) {
    g_real_list_characters(scene, parameters, index, passed_on);
    if ((uintptr_t)scene != atomic_load_explicit(&g_active_scene, memory_order_acquire)) {
        return;
    }
    int32_t view;
    memcpy(&view, scene + SCENE_VIEW, sizeof view);
    if (view != SHADOW_VIEW) {
        return;
    }
    const WSModCastersDropped dropped = wsmod_shadow_casters_drop(scene, g_planes, g_from_sun, &g_unseen);
    atomic_fetch_add_explicit(&g_listed, dropped.listed, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_dropped, dropped.dropped, memory_order_relaxed);
}

/// Replacement for FUN_1402f64d0 (see QueuePose): a character left out at the last shadow render is not queued by
/// distance. Every other queueing is the game's, so one listed for a view is always queued.
///
/// @param model  The model.
/// @param on     Nonzero to put it on.
static void queue_pose_detour(uint8_t* model, const int32_t on) {
    const uintptr_t returns_to = (uintptr_t)__builtin_return_address(0);
    const bool by_distance = returns_to == g_distance_returns[0] || returns_to == g_distance_returns[1];
    if (by_distance && on != 0 && wsmod_model_set_find(&g_unseen, model, nullptr)) {
        atomic_fetch_add_explicit(&g_not_queued, 1, memory_order_relaxed);
        return;
    }
    g_real_queue_pose(model, on);
}

/// Checks the bytes, then hooks all three functions or none.
void wsmod_unseen_characters_install() {
    bool known = wsmod_game_image_matches(SHADOW_RENDER_RVA, SHADOW_RENDER_BYTES, sizeof SHADOW_RENDER_BYTES) &&
        wsmod_game_image_matches(LIST_CHARACTERS_RVA, LIST_CHARACTERS_BYTES, sizeof LIST_CHARACTERS_BYTES) &&
        wsmod_game_image_matches(QUEUE_POSE_RVA, QUEUE_POSE_BYTES, sizeof QUEUE_POSE_BYTES);
    for (size_t i = 0; i < DISTANCE_CALLS; i++) {
        const uint32_t call = DISTANCE_CALL_RVAS[i];
        known = known && wsmod_game_image_matches(call, DISTANCE_CALL_BYTES, sizeof DISTANCE_CALL_BYTES);
        g_distance_returns[i] = wsmod_game_image_base() + call + sizeof DISTANCE_CALL_BYTES;
    }
    if (!known) {
        wsmod_log("parallel_poses: skip_unseen: the scene's code is not the build this knows, no pose left out");
        return;
    }
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_unseen_off", 1000);
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, QUEUE_POSE_RVA, (void*)queue_pose_detour, (void**)&g_real_queue_pose);
    wsmod_hook_list_add(&hooks, LIST_CHARACTERS_RVA, (void*)list_characters_detour, (void**)&g_real_list_characters);
    wsmod_hook_list_add(&hooks, SHADOW_RENDER_RVA, (void*)shadow_render_detour, (void**)&g_real_shadow_render);
    if (!wsmod_hook_list_install(&hooks, "parallel_poses: skip_unseen")) {
        wsmod_log("parallel_poses: skip_unseen: hook failed, no pose left out");
        return;
    }
    wsmod_log("parallel_poses: skip_unseen: characters out of view whose shadows are too are left out of the shadow "
              "map and of the poses");
}

/// Keeps it; a change forgets the models left out, which were the other scene's.
void wsmod_unseen_characters_set_world(const uint8_t* scene) {
    if (scene != g_world_models) {
        g_world_models = scene;
        wsmod_model_set_clear(&g_unseen);
    }
}

/// Per shadow render; nothing before the first.
void wsmod_unseen_characters_log() {
    const uint64_t listed = atomic_exchange_explicit(&g_listed, 0, memory_order_relaxed);
    const uint64_t dropped = atomic_exchange_explicit(&g_dropped, 0, memory_order_relaxed);
    const uint64_t not_queued = atomic_exchange_explicit(&g_not_queued, 0, memory_order_relaxed);
    if (g_renders > 0) {
        const double renders = (double)g_renders;
        wsmod_log("parallel_poses: skip_unseen: per frame (%llu frames): %.1f characters in the shadow map's reach, "
                  "%.1f left out of it; %.1f not queued by distance", (unsigned long long)g_renders,
                  (double)listed / renders, (double)dropped / renders, (double)not_queued / renders);
    }
    g_renders = 0;
}
