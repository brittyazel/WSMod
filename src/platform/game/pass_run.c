// pass_run.c - the hook on the render queue's pass runner (see pass_run.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_run.h"

#include "image.h"

#include "../hook.h"
#include "../log.h"

#include <string.h>

static constexpr uint32_t PASS_RUN_RVA = 0x7c2170;
static constexpr uint8_t PASS_RUN_BYTES[] = {
        0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48,
    };
/// The world's shadow map's pass of models: pass 0, run by the call returning here (in FUN_140361170).
static constexpr uint32_t SHADOW_SITE = 0x361395;
static constexpr int32_t SHADOW_PASS = 0;
/// Where the queue keeps which passes' lists are sorted (a bit each).
static constexpr size_t QUEUE_SORTED = 0x38;

/// FUN_1407c2170: draws a pass of the render queue.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items: those whose mask has a bit of it.
/// @return An HRESULT.
typedef uint64_t PassRun(void* queue, int32_t pass, uint32_t mask);

static PassRun pass_run_detour;
static PassRun* g_real_pass_run;
static WSModPassDrawer* g_drawer;
static WSModShadowPassSplit g_split;
static bool g_has_split;

/// Replacement for the runner (see PassRun): the pass drawn by the feature that draws them, or the game; the shadow
/// map's between the split's two halves, or left out.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items.
/// @return The result of drawing it.
static uint64_t pass_run_detour(void* queue, const int32_t pass, const uint32_t mask) {
    const uint32_t site = wsmod_game_image_rva_of(__builtin_return_address(0));
    const bool split = g_has_split && site == SHADOW_SITE && pass == SHADOW_PASS;
    uint64_t result = 0;
    if (!split || g_split.before(queue, pass, mask)) {
        result = g_drawer ? g_drawer(queue, pass, mask, site) : g_real_pass_run(queue, pass, mask);
    }
    if (split) {
        g_split.after(queue, pass, mask);
    }
    return result;
}

/// Checks the first bytes until they have matched once: after that they may be this module's own hook.
bool wsmod_pass_run_known() {
    static bool known;
    known = known || wsmod_game_image_matches(PASS_RUN_RVA, PASS_RUN_BYTES, sizeof PASS_RUN_BYTES);
    return known;
}

/// Checks the game's code and installs the hook, once.
///
/// @return True if the hook is in place.
static bool install_hook() {
    static bool installed;
    if (installed) {
        return true;
    }
    if (!wsmod_pass_run_known()) {
        wsmod_log("game/pass_run: the render queue's runner is not where this build expects, nothing hooked");
        return false;
    }
    if (!wsmod_hook_install(PASS_RUN_RVA, (void*)pass_run_detour, (void**)&g_real_pass_run)) {
        wsmod_log("game/pass_run: hooking the render queue's runner failed");
        return false;
    }
    installed = true;
    return true;
}

/// Keeps the drawer once the hook is in place. Both are set only during startup, before the game renders.
bool wsmod_pass_run_draw_with(WSModPassDrawer* drawer) {
    if (g_drawer) {
        wsmod_log("game/pass_run: another feature draws the passes already");
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_drawer = drawer;
    return true;
}

/// Keeps the split once the hook is in place.
bool wsmod_pass_run_split_shadows(const WSModShadowPassSplit* split) {
    if (g_has_split) {
        wsmod_log("game/pass_run: another feature splits the shadow map's pass already");
        return false;
    }
    if (!install_hook()) {
        return false;
    }
    g_split = *split;
    g_has_split = true;
    return true;
}

/// The trampoline.
uint64_t wsmod_pass_run_game(void* queue, const int32_t pass, const uint32_t mask) {
    return g_real_pass_run(queue, pass, mask);
}

/// Draws a pass marked as sorted while it is drawn, so that the runner leaves its list as it is.
///
/// @param drawer  What draws it; nullptr: the game's runner.
/// @param queue   The render queue.
/// @param pass    The pass to draw.
/// @param mask    Which items.
/// @return The result of drawing it.
static uint64_t draw_unsorted(WSModPassDrawer* drawer, void* queue, const int32_t pass, const uint32_t mask) {
    uint8_t* at = (uint8_t*)queue + QUEUE_SORTED;
    uint64_t sorted;
    memcpy(&sorted, at, sizeof sorted);
    const uint64_t marked = sorted | (uint64_t)1 << pass;
    memcpy(at, &marked, sizeof marked);
    const uint64_t result = drawer ? drawer(queue, pass, mask, SHADOW_SITE) : g_real_pass_run(queue, pass, mask);
    memcpy(at, &sorted, sizeof sorted);
    return result;
}

/// With the game's runner.
uint64_t wsmod_pass_run_game_unsorted(void* queue, const int32_t pass, const uint32_t mask) {
    return draw_unsorted(nullptr, queue, pass, mask);
}

/// With the drawer, told that the call is the shadow map's.
uint64_t wsmod_pass_run_shadows_unsorted(void* queue, const int32_t pass, const uint32_t mask) {
    return draw_unsorted(g_drawer, queue, pass, mask);
}
