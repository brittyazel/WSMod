// render_stage.c - the hook on the main pass's steps (see render_stage.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "render_stage.h"

#include "image.h"

#include "../hook.h"
#include "../log.h"

#include <stddef.h>
#include <stdint.h>

static constexpr uint32_t STAGE_RVA = 0x25a310;
static constexpr uint8_t STAGE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x60,
    };

/// A call of it in the main pass: `mov edx, <stage>; mov rax, [rcx]; call [rax+0x30]`.
#define CALL_LENGTH 11

typedef struct {
    uint32_t rva;
    uint8_t bytes[CALL_LENGTH];
} StageCall;

static constexpr StageCall CALLS[WSMOD_STAGE_STEPS] = {
        [WSMOD_STAGE_SOLID_DRAWN] = {
            .rva = 0x3603c0, .bytes = {0xba, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01, 0xff, 0x50, 0x30},
        },
        [WSMOD_STAGE_HAZE_LAID] = {
            .rva = 0x36073d, .bytes = {0xba, 0x0a, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01, 0xff, 0x50, 0x30},
        },
    };

/// How many functions a step can have.
static constexpr size_t MOST_WATCHERS = 4;

/// FUN_14025a310: the renderer's helper steps the frame to a stage (slot 6 of C_140b60750).
///
/// @param helper  The helper.
/// @param stage   The stage.
/// @return Whether the stage is to be drawn.
typedef uint64_t RenderStage(void* helper, int32_t stage);

static RenderStage render_stage_detour;
static RenderStage* g_real_render_stage;
static WSModStageReached* g_watchers[WSMOD_STAGE_STEPS][MOST_WATCHERS];
static size_t g_counts[WSMOD_STAGE_STEPS];

/// Replacement for FUN_14025a310 (see RenderStage): the functions of the step this call is, then the game's.
///
/// @param helper  The helper.
/// @param stage   The stage.
/// @return What the game's function returns.
static uint64_t render_stage_detour(void* helper, const int32_t stage) {
    const uint32_t site = wsmod_game_image_rva_of(__builtin_return_address(0));
    for (size_t step = 0; step < WSMOD_STAGE_STEPS; step++) {
        if (site == CALLS[step].rva + CALL_LENGTH) {
            for (size_t i = 0; i < g_counts[step]; i++) {
                g_watchers[step][i]();
            }
        }
    }
    return g_real_render_stage(helper, stage);
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    static bool installed;
    if (installed) {
        return true;
    }
    bool known = wsmod_game_image_matches(STAGE_RVA, STAGE_BYTES, sizeof STAGE_BYTES);
    for (size_t step = 0; step < WSMOD_STAGE_STEPS; step++) {
        known = known && wsmod_game_image_matches(CALLS[step].rva, CALLS[step].bytes, CALL_LENGTH);
    }
    if (!known) {
        wsmod_log("game/render_stage: the main pass's steps are not where this build expects, nothing hooked");
        return false;
    }
    if (!wsmod_hook_install(STAGE_RVA, (void*)render_stage_detour, (void**)&g_real_render_stage)) {
        wsmod_log("game/render_stage: hooking the main pass's steps failed");
        return false;
    }
    installed = true;
    return true;
}

/// Keeps the function once the hook is in place: only during startup, before the game renders.
bool wsmod_render_stage_watch(const WSModStageStep step, WSModStageReached* reached) {
    if (g_counts[step] == MOST_WATCHERS) {
        wsmod_log("game/render_stage: too many features watch a step");
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_watchers[step][g_counts[step]] = reached;
    g_counts[step]++;
    return true;
}
