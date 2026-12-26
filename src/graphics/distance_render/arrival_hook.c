// arrival_hook.c - see arrival_hook.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "arrival_hook.h"

#include "object_arrival.h"
#include "object_fade.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <string.h>

/// Where the function has a thing's solidity by its distance in xmm2, before it keeps that from being below 0:
/// `maxss xmm3, xmm2; comiss xmm3, xmm10; jbe`. The thing is in rbx, the scene in rdi, and the stack is aligned.
static constexpr uint32_t SOLIDITY_RVA = 0x364720;
#define SOLIDITY "F3 0F 5F DA 41 0F 2F DA 76 38 48 8B 4B 30"

/// What a scene has where: which kind of view is drawn (1: the camera's), the view distance, how large a metre is on
/// the screen, and whether sizes on the screen are looked at (0: no).
static constexpr size_t SCENE_VIEW = 0x1818;
static constexpr int32_t CAMERA_VIEW = 1;
static constexpr size_t SCENE_VIEW_DISTANCE = 0x10a0;
static constexpr size_t SCENE_SCALE = 0x514;
static constexpr size_t SCENE_BY_SIZE = 0x52c;
/// And a thing: the sphere around it, and its box.
static constexpr size_t THING_CENTRE = 0x290;
static constexpr size_t THING_RADIUS = 0x2a0;
static constexpr size_t THING_MIN = 0x2b0;
static constexpr size_t THING_MAX = 0x2c0;

/// The game's setting world.propScreenHeightPercentMin: its highest level, and a value for each; and the level that is
/// set (a pointer to it).
static constexpr uint32_t SIZE_LEVELS_RVA = 0xc43f10;
static constexpr uint32_t SIZE_VALUES_RVA = 0xc43f20;
static constexpr uint32_t LEVEL_POINTER_RVA = 0xc63750;
static constexpr int32_t MOST_LEVELS = 4;

static const int32_t* g_highest_level;
static const float* g_size_values;
static const int32_t* const* g_level;

/// Written between frames, and read by the job that lists things, which each frame waits for.
static WSModViewpoints g_views;
static const uint8_t* g_scene; ///< nullptr: nothing is changed.
static float g_least_size; ///< Of this size on the screen things are gone; 0: that is not known.

/// Where the game's code goes on.
__attribute__((used)) static void* g_solidity_goes_on;

/// What the hook jumps to: keeps every register the game's code may still need, calls solidity and puts what it returns
/// into xmm2. The game's compiler keeps numbers in registers its functions could lose, so all are kept.
/// Entered by a jump from the middle of a function, with no return address of its own: it has no unwind information.
void arrival_thunk();
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl arrival_thunk\n"
    ".def arrival_thunk; .scl 2; .type 32; .endef\n"
    "arrival_thunk:\n"
    "    subq $192, %rsp\n"
    "    movq %rax, 128(%rsp)\n"
    "    movq %rcx, 136(%rsp)\n"
    "    movq %rdx, 144(%rsp)\n"
    "    movq %r8, 152(%rsp)\n"
    "    movq %r9, 160(%rsp)\n"
    "    movq %r10, 168(%rsp)\n"
    "    movq %r11, 176(%rsp)\n"
    "    movaps %xmm0, 32(%rsp)\n"
    "    movaps %xmm1, 48(%rsp)\n"
    "    movaps %xmm3, 64(%rsp)\n"
    "    movaps %xmm4, 80(%rsp)\n"
    "    movaps %xmm5, 96(%rsp)\n"
    "    movq %rbx, %rcx\n"
    "    movq %rdi, %rdx\n"
    "    call arrival_solidity\n"
    "    movaps %xmm0, %xmm2\n"
    "    movaps 32(%rsp), %xmm0\n"
    "    movaps 48(%rsp), %xmm1\n"
    "    movaps 64(%rsp), %xmm3\n"
    "    movaps 80(%rsp), %xmm4\n"
    "    movaps 96(%rsp), %xmm5\n"
    "    movq 128(%rsp), %rax\n"
    "    movq 136(%rsp), %rcx\n"
    "    movq 144(%rsp), %rdx\n"
    "    movq 152(%rsp), %r8\n"
    "    movq 160(%rsp), %r9\n"
    "    movq 168(%rsp), %r10\n"
    "    movq 176(%rsp), %r11\n"
    "    addq $192, %rsp\n"
    "    jmp *g_solidity_goes_on(%rip)\n"
);

/// Reads a number of the game's.
///
/// @param object  The object.
/// @param at      Where in it.
/// @return It.
static float number_at(const uint8_t* object, const size_t at) {
    float number;
    memcpy(&number, object + at, sizeof number);
    return number;
}

/// What arrival_thunk calls: how solid a thing is.
///
/// @param thing     The thing.
/// @param scene     The scene it is listed for.
/// @param distance  How solid it is by its distance, up to 1; can be below 0.
/// @return That, less while it comes up.
float arrival_solidity(const uint8_t* thing, const uint8_t* scene, float distance);

/// See above.
__attribute__((used)) float arrival_solidity(const uint8_t* thing, const uint8_t* scene, const float distance) {
    int32_t view;
    memcpy(&view, scene + SCENE_VIEW, sizeof view);
    if (scene != g_scene || view != CAMERA_VIEW || distance <= 0.0f) {
        return distance;
    }
    float size_distance = 0.0f;
    if (g_least_size > 0.0f && number_at(scene, SCENE_BY_SIZE) != 0.0f) {
        size_distance = 2.0f * number_at(thing, THING_RADIUS) * number_at(scene, SCENE_SCALE) / g_least_size;
    }
    const WSModThing known = {
            .min = (const float*)(thing + THING_MIN), .max = (const float*)(thing + THING_MAX),
            .centre = (const float*)(thing + THING_CENTRE), .view_distance = number_at(scene, SCENE_VIEW_DISTANCE),
            .size_distance = size_distance,
        };
    return distance * wsmod_arrival(&g_views, &known);
}

/// Checks the bytes, then hooks them.
bool wsmod_arrival_hook_install() {
    g_highest_level = wsmod_game_image_rva_to_ptr(SIZE_LEVELS_RVA, sizeof *g_highest_level);
    g_size_values = wsmod_game_image_rva_to_ptr(SIZE_VALUES_RVA, MOST_LEVELS * sizeof *g_size_values);
    g_level = wsmod_game_image_rva_to_ptr(LEVEL_POINTER_RVA, sizeof *g_level);
    if (!g_highest_level || !g_size_values || !g_level ||
        !wsmod_game_image_matches_pattern(SOLIDITY_RVA, SOLIDITY)) {
        wsmod_log("distance_render: the code that lists objects is not the build this knows: they come up at once");
        return false;
    }
    if (!wsmod_hook_install(SOLIDITY_RVA, (void*)arrival_thunk, &g_solidity_goes_on)) {
        wsmod_log("distance_render: could not hook the listing of objects: they come up at once");
        return false;
    }
    return true;
}

/// Of what size on the screen things are gone, as the game works it out.
///
/// @return It, or 0 if it is not known.
static float least_size() {
    const int32_t* level_at = *g_level;
    if (!level_at) {
        return 0.0f;
    }
    const int32_t level = *level_at < *g_highest_level ? *level_at : *g_highest_level;
    return level >= 0 && level < MOST_LEVELS ? g_size_values[level] * wsmod_object_fade_gone() : 0.0f;
}

/// Notes where the scene is seen from.
void wsmod_arrival_hook_frame(const uint8_t* scene) {
    if (scene) {
        WSModViewpoint now = {.at_ms = wsmod_clock_ms(wsmod_clock_ticks())};
        memcpy(now.middle, scene + WSMOD_SCENE_MIDDLE, sizeof now.middle);
        memcpy(now.eye, scene + WSMOD_SCENE_EYE, sizeof now.eye);
        wsmod_viewpoints_note(&g_views, &now);
        g_least_size = least_size();
    }
    else {
        g_views.count = 0;
        g_views.moved = 0.0f;
    }
    g_scene = scene;
}
