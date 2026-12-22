// far_faces.c - the hook on the characters' face step (see far_faces.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_faces.h"

#include "face_turns.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

static constexpr uint32_t WORK_OUT_FACE_RVA = 0x1e3e40;
static constexpr uint8_t WORK_OUT_FACE_BYTES[] = {
        0x40, 0x55, 0x41, 0x57, 0x48, 0x8d, 0x6c, 0x24, 0xd8, 0x48, 0x81, 0xec, 0x28, 0x01, 0x00, 0x00,
    };
/// The world's characters' call of it, in their update for drawing (FUN_14046f1c0): `call [rax + 0x158]`. The game's
/// character windows (FUN_1404f5aa0) call it too, for a character placed in the window's own space.
static constexpr uint32_t WORLD_CALL_RVA = 0x470314;
static constexpr uint8_t WORLD_CALL_BYTES[] = {0xff, 0x90, 0x58, 0x01, 0x00, 0x00};
/// Where a character's put-together body (class C_140b60160) keeps its model, and the weight its face was last worked
/// out with.
static constexpr size_t BODY_MODEL = 0x128;
static constexpr size_t BODY_FACE_WEIGHT = 0xc68;
/// Where a model keeps its place in the world (the last row of its matrix).
static constexpr size_t MODEL_PLACE = 0x80;

/// Past this from the camera, in metres, a face waits for its turn...
static constexpr float FAR_METRES = 40.0f;
/// ...which comes this often.
static constexpr uint32_t PERIOD_MS = 500;

/// FUN_1401e3e40: works out a character's face.
///
/// @param body    The character's put-together body.
/// @param weight  How much of the face to put on, 0 to 1.
typedef void WorkOutFace(uint8_t* body, float weight);

static WorkOutFace work_out_face_detour;
static WorkOutFace* g_real_work_out_face;
static uintptr_t g_world_return; ///< Where the world's call returns to.
static WSModFileSwitch g_off_switch;
static atomic_bool g_off; ///< The switch, for the job system's threads (main thread writes).
static WSModFaceTurns g_turns;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_asked;
static atomic_ullong g_left_out;

/// Whether a body in the world is far from the camera. In doubt (no model or no world yet, or a place
/// that is no number) it is not.
///
/// @param body  The body.
/// @return True past FAR_METRES.
static bool is_far(const uint8_t* body) {
    const uint8_t* model;
    memcpy(&model, body + BODY_MODEL, sizeof model);
    const uint8_t* scene = wsmod_scene_view_world();
    if (!model || !scene) {
        return false;
    }
    float place[3];
    float eye[3];
    memcpy(place, model + MODEL_PLACE, sizeof place);
    memcpy(eye, scene + WSMOD_SCENE_EYE, sizeof eye);
    float squared = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        const float gap = place[axis] - eye[axis];
        squared += gap * gap;
    }
    return squared > FAR_METRES * FAR_METRES;
}

/// Replacement for FUN_1401e3e40 (see WorkOutFace), on any thread: a far character's face waits for its turn, unless it
/// is asked for with another weight than the last time. Only the world's call: a character in a window is always near.
///
/// @param body    The character's put-together body.
/// @param weight  How much of the face to put on.
static void work_out_face_detour(uint8_t* body, const float weight) {
    if ((uintptr_t)__builtin_return_address(0) != g_world_return) {
        g_real_work_out_face(body, weight);
        return;
    }
    atomic_fetch_add_explicit(&g_asked, 1, memory_order_relaxed);
    float last_weight;
    memcpy(&last_weight, body + BODY_FACE_WEIGHT, sizeof last_weight);
    if (!atomic_load_explicit(&g_off, memory_order_relaxed) && weight == last_weight && is_far(body) &&
        !wsmod_face_turns_due(&g_turns, body, GetTickCount(), PERIOD_MS)) {
        atomic_fetch_add_explicit(&g_left_out, 1, memory_order_relaxed);
        return;
    }
    g_real_work_out_face(body, weight);
}

/// Checks the bytes, then hooks it.
void wsmod_far_faces_install() {
    if (!wsmod_game_image_matches(WORK_OUT_FACE_RVA, WORK_OUT_FACE_BYTES, sizeof WORK_OUT_FACE_BYTES) ||
        !wsmod_game_image_matches(WORLD_CALL_RVA, WORLD_CALL_BYTES, sizeof WORLD_CALL_BYTES)) {
        wsmod_log("pose_cull: the characters' face code is not the build this knows; every face is worked out");
        return;
    }
    g_world_return = wsmod_game_image_base() + WORLD_CALL_RVA + sizeof WORLD_CALL_BYTES;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_far_faces_off", 1000);
    if (!wsmod_hook_install(WORK_OUT_FACE_RVA, (void*)work_out_face_detour, (void**)&g_real_work_out_face)) {
        wsmod_log("pose_cull: hooking the characters' face code failed; every face is worked out");
        return;
    }
    wsmod_log("pose_cull: the faces of characters over %.0f m away are worked out every %u ms", (double)FAR_METRES,
              PERIOD_MS);
}

/// Logs the switch's change and passes it on.
void wsmod_far_faces_look_at_switch(const uint64_t now_ms) {
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("pose_cull: far faces: %s", g_off_switch.on ? "worked out every frame" : "in turns again");
        atomic_store_explicit(&g_off, g_off_switch.on, memory_order_relaxed);
    }
}

/// Counts it.
void wsmod_far_faces_frame() {
    g_frames++;
}

/// Per frame; nothing before the first.
void wsmod_far_faces_log() {
    const uint64_t asked = atomic_exchange_explicit(&g_asked, 0, memory_order_relaxed);
    const uint64_t left_out = atomic_exchange_explicit(&g_left_out, 0, memory_order_relaxed);
    if (g_frames > 0) {
        const double frames = (double)g_frames;
        wsmod_log("pose_cull: faces: per frame (%llu frames): %.1f of characters drawn, %.1f left for a later frame "
                  "(%s)", (unsigned long long)g_frames, (double)asked / frames, (double)left_out / frames,
                  g_off_switch.on ? "off" : "on");
    }
    g_frames = 0;
}
