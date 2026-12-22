// distance_poses.c - the hook on the model's "has this bone" (see distance_poses.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "distance_poses.h"

#include "game_model.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

static constexpr uint32_t HAS_BONE_RVA = 0x2fb070;
static constexpr uint8_t HAS_BONE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b, 0x01, 0x48, 0x63, 0xda,
        0x48, 0x8d, 0x54, 0x24, 0x20, 0x48, 0x8b, 0xf9,
    };
/// The character update's two questions, one for each bone: `call [r8 + 0x350]`.
static constexpr uint32_t QUESTION_RVAS[] = {0x467b90, 0x467be3};
static constexpr uint8_t QUESTION_BYTES[] = {0x41, 0xff, 0x90, 0x50, 0x03, 0x00, 0x00};
static constexpr size_t QUESTIONS = sizeof QUESTION_RVAS / sizeof QUESTION_RVAS[0];

/// FUN_1402fb070: whether a model has a bone.
///
/// @param model  The model.
/// @param bone   The bone's number.
/// @return 1 or 0.
typedef uint64_t HasBone(uint8_t* model, uint32_t bone);

static HasBone has_bone_detour;
static HasBone* g_real_has_bone;
/// Where the two questions return to.
static uintptr_t g_question_returns[QUESTIONS];
static WSModFileSwitch g_off_switch;
static WSModPoseCullSwitches* g_look_at_switches; ///< The other parts'.

// since the last log (the characters' update runs on the main thread)
static uint64_t g_frames;
static uint64_t g_asked; ///< First questions, one a character...
static uint64_t g_spared; ///< ...of them, those whose pose was not worked out for it.

/// Replacement for FUN_1402fb070 (see HasBone): "no" to the character update when finding the bone would work out the
/// model's pose; every other question is the game's.
///
/// @param model  The model.
/// @param bone   The bone's number.
/// @return 1 or 0.
static uint64_t has_bone_detour(uint8_t* model, const uint32_t bone) {
    const uintptr_t returns_to = (uintptr_t)__builtin_return_address(0);
    const bool first = returns_to == g_question_returns[0];
    if (!first && returns_to != g_question_returns[1]) {
        return g_real_has_bone(model, bone);
    }
    if (first) {
        const uint64_t now_ms = GetTickCount64();
        if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
            wsmod_log("pose_cull: poses only to tell how far characters are: %s",
                      g_off_switch.on ? "worked out" : "left out again");
        }
        g_look_at_switches(now_ms);
    }
    const bool spared = !g_off_switch.on && wsmod_game_model_lookup_would_evaluate(model);
    if (first) {
        g_asked++;
        g_spared += spared ? 1 : 0;
    }
    return spared ? 0 : g_real_has_bone(model, bone);
}

/// Checks the function's bytes and both calls', then hooks it.
bool wsmod_distance_poses_install(WSModPoseCullSwitches* look_at_switches) {
    g_look_at_switches = look_at_switches;
    bool known = wsmod_game_image_matches(HAS_BONE_RVA, HAS_BONE_BYTES, sizeof HAS_BONE_BYTES);
    for (size_t i = 0; i < QUESTIONS; i++) {
        const uint32_t question = QUESTION_RVAS[i];
        known = known && wsmod_game_image_matches(question, QUESTION_BYTES, sizeof QUESTION_BYTES);
        g_question_returns[i] = wsmod_game_image_base() + question + sizeof QUESTION_BYTES;
    }
    if (!known) {
        wsmod_log("pose_cull: the character update's code is not the build this knows; poses are still worked out "
                  "to tell how far characters are");
        return false;
    }
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_distance_poses_off", 1000);
    if (!wsmod_hook_install(HAS_BONE_RVA, (void*)has_bone_detour, (void**)&g_real_has_bone)) {
        wsmod_log("pose_cull: hook failed; poses are still worked out to tell how far characters are");
        return false;
    }
    wsmod_log("pose_cull: no pose is worked out only to tell how far a character is");
    return true;
}

/// Counts it.
void wsmod_distance_poses_frame() {
    g_frames++;
}

/// Per frame; nothing before the first.
void wsmod_distance_poses_log() {
    if (g_frames > 0) {
        const double frames = (double)g_frames;
        wsmod_log("pose_cull: distances: per frame (%llu frames): %.1f characters measured to a bone, %.1f to "
                  "their own point, whose poses are out of date (%s)", (unsigned long long)g_frames,
                  (double)(g_asked - g_spared) / frames, (double)g_spared / frames, g_off_switch.on ? "off" : "on");
    }
    g_frames = 0;
    g_asked = 0;
    g_spared = 0;
}
