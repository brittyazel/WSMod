// ground_heights.c - the hook on the question how high the ground is (see ground_heights.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_heights.h"

#include "ground_memory.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

static constexpr uint32_t ASK_GROUND_RVA = 0x36d040;
static constexpr uint8_t ASK_GROUND_BYTES[] = {
        0x40, 0x55, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0xe0, 0x00, 0x00, 0x00, 0x41, 0x8b, 0xe9, 0x49, 0x8b, 0xf0,
    };
/// The question of a pose being worked out (FUN_140300fd0), for a bone that follows the ground: `call [rax + 0x1b8];
/// test eax, eax`.
static constexpr uint32_t POSE_CALL_RVA = 0x3037c0;
static constexpr uint8_t POSE_CALL_BYTES[] = {0xff, 0x90, 0xb8, 0x01, 0x00, 0x00, 0x85, 0xc0};
static constexpr uint32_t POSE_CALL_LENGTH = 6;

/// What is asked for: the height alone. (A bone that turns with the slope asks for that too: 2.)
static constexpr uint32_t WANTS_HEIGHT = 1;
/// Where the answer has it.
static constexpr size_t ANSWER_HEIGHT = 0x20;

/// FUN_14036d040: finds what a scene has at a place.
///
/// @param scene   The scene.
/// @param at      The place (four floats).
/// @param answer  Receives what was wanted.
/// @param wants   What, a bit each.
/// @param object  Something to go by as well; nullptr from a pose.
/// @return 0 if there is nothing.
typedef uint64_t AskGround(uint8_t* scene, const float* at, uint8_t* answer, uint32_t wants, void* object);

static AskGround ask_ground_detour;
static AskGround* g_real_ask_ground;
static uintptr_t g_pose_return; ///< Where a pose's question returns to.
static WSModFileSwitch g_off_switch;
static atomic_bool g_off; ///< The switch, for the job system's threads (main thread writes).
static WSModGroundMemory g_memory;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_asked;
static atomic_ullong g_remembered;

/// Replacement for FUN_14036d040 (see AskGround), on any thread: a pose that only wants the height gets the one kept
/// for the place, if there is one.
///
/// @param scene   The scene.
/// @param at      The place.
/// @param answer  Receives what was wanted.
/// @param wants   What.
/// @param object  Passed through.
/// @return What the game's function returned; 1 for a height that was kept.
static uint64_t ask_ground_detour(uint8_t* scene, const float* at, uint8_t* answer, const uint32_t wants,
                                  void* object) {
    if ((uintptr_t)__builtin_return_address(0) != g_pose_return || wants != WANTS_HEIGHT || object != nullptr) {
        return g_real_ask_ground(scene, at, answer, wants, object);
    }
    atomic_fetch_add_explicit(&g_asked, 1, memory_order_relaxed);
    if (atomic_load_explicit(&g_off, memory_order_relaxed)) {
        return g_real_ask_ground(scene, at, answer, wants, object);
    }
    const uint64_t mark = wsmod_ground_memory_mark(scene, at);
    const uint32_t now_ms = GetTickCount();
    float height;
    if (wsmod_ground_memory_find(&g_memory, mark, now_ms, &height)) {
        memcpy(answer + ANSWER_HEIGHT, &height, sizeof height);
        atomic_fetch_add_explicit(&g_remembered, 1, memory_order_relaxed);
        return 1;
    }
    const uint64_t found = g_real_ask_ground(scene, at, answer, wants, object);
    if (found != 0) {
        memcpy(&height, answer + ANSWER_HEIGHT, sizeof height);
        wsmod_ground_memory_keep(&g_memory, mark, now_ms, height);
    }
    return found;
}

/// Checks the bytes, then hooks it.
void wsmod_ground_heights_install() {
    if (!wsmod_game_image_matches(ASK_GROUND_RVA, ASK_GROUND_BYTES, sizeof ASK_GROUND_BYTES) ||
        !wsmod_game_image_matches(POSE_CALL_RVA, POSE_CALL_BYTES, sizeof POSE_CALL_BYTES)) {
        wsmod_log("pose_cull: the code that looks for the ground is not the build this knows; it does so every time");
        return;
    }
    g_pose_return = wsmod_game_image_base() + POSE_CALL_RVA + POSE_CALL_LENGTH;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\reuse_ground_off");
    if (!wsmod_hook_install(ASK_GROUND_RVA, (void*)ask_ground_detour, (void**)&g_real_ask_ground)) {
        wsmod_log("pose_cull: hooking the code that looks for the ground failed; it does so every time");
        return;
    }
    wsmod_log("pose_cull: the ground under a character that hardly moves is looked for about once a second");
}

/// Logs the switch's change and passes it on.
void wsmod_ground_heights_look_at_switch(const uint64_t now_ms) {
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("pose_cull: the ground: %s", g_off_switch.on ? "looked for every time" : "remembered again");
        atomic_store_explicit(&g_off, g_off_switch.on, memory_order_relaxed);
    }
}

/// Counts it.
void wsmod_ground_heights_frame() {
    g_frames++;
}

/// Per frame; nothing before the first.
void wsmod_ground_heights_log() {
    const uint64_t asked = atomic_exchange_explicit(&g_asked, 0, memory_order_relaxed);
    const uint64_t remembered = atomic_exchange_explicit(&g_remembered, 0, memory_order_relaxed);
    if (g_frames > 0) {
        const double frames = (double)g_frames;
        wsmod_log("pose_cull: ground: per frame (%llu frames): asked for by %.1f bones, remembered for %.1f (%s)",
                  (unsigned long long)g_frames, (double)asked / frames, (double)remembered / frames,
                  g_off_switch.on ? "off" : "on");
    }
    g_frames = 0;
}
