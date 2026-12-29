// pass_run - the render queue's pass runner, shared by the features that change how a pass is drawn
//
// The game draws a pass of its render queue with FUN_1407c2170(queue, pass, mask) (build 16042): it sorts the pass's
// list once, then hands runs of items that can go together to their handlers' draws, leaving out every item without a
// bit of `mask`. This module owns the single hook on it, so features can act on it without hooking it twice:
//   - one feature may draw the passes its own way in the runner's place (parallel_draws);
//   - one may split the world's shadow map pass: take items out before it is drawn, and draw them after.
// The hook is installed only if the function starts with the bytes this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_PASS_RUN_H
#define WSMOD_GAME_PASS_RUN_H

#include <stdint.h>

/// Where the call that runs the pass of the world's shadow map's models returns to (in FUN_140361170); it is pass 0.
constexpr uint32_t WSMOD_SHADOW_PASS_SITE = 0x361395;

/// Draws a pass in the runner's place, on the thread that called it (it may be any).
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items: those whose mask has a bit of it.
/// @param site   Where the game's call returns to, as an RVA: which of its passes this is.
/// @return What the runner would (an HRESULT).
typedef uint64_t WSModPassDrawer(void* queue, int32_t pass, uint32_t mask, uint32_t site);

/// What a feature does around the world's shadow map pass, on the thread that renders.
typedef struct {
    /// Runs before the pass is drawn.
    ///
    /// @param queue  The render queue.
    /// @param pass   The pass.
    /// @param mask   Which items are drawn.
    /// @return False to leave the pass itself out: only `after` draws anything.
    bool (*before)(void* queue, int32_t pass, uint32_t mask);

    /// Runs once it is drawn, with the same arguments.
    void (*after)(void* queue, int32_t pass, uint32_t mask);
} WSModShadowPassSplit;

/// Call to check, before hooking anything, that the runner is the build this was written for.
///
/// @return True if its first bytes are what this build has, or were before this module hooked it.
[[nodiscard]] bool wsmod_pass_run_known();

/// Call from a feature's apply to draw every pass in the runner's place. The first call of either installs the hook.
///
/// @param drawer  The function to draw with.
/// @return False if the game's code is not known, the hook cannot be installed, or another feature draws already. The
///         reason is in the log; the game draws as before.
[[nodiscard]] bool wsmod_pass_run_draw_with(WSModPassDrawer* drawer);

/// Call from a feature's apply to split the shadow map's pass.
///
/// @param split  What to do around it; copied.
/// @return False as wsmod_pass_run_draw_with.
[[nodiscard]] bool wsmod_pass_run_split_shadows(const WSModShadowPassSplit* split);

/// Call, from a drawer or a split, to draw a pass with the game's own runner.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items.
/// @return The runner's result (an HRESULT).
uint64_t wsmod_pass_run_game(void* queue, int32_t pass, uint32_t mask);

/// As wsmod_pass_run_game, but the list is drawn in the order it is in. The runner sorts a pass's list the first time
/// it draws it, by the count of items the queue was given: a list holding only some of them must not be sorted.
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items.
/// @return The runner's result (an HRESULT).
uint64_t wsmod_pass_run_game_unsorted(void* queue, int32_t pass, uint32_t mask);

/// Call from the split to draw a list of the world's shadow map's pass as that pass itself is drawn: by the feature
/// that draws the passes, if there is one. It is not sorted (as wsmod_pass_run_game_unsorted).
///
/// @param queue  The render queue.
/// @param pass   The pass to draw.
/// @param mask   Which items.
/// @return The result of drawing it (an HRESULT).
uint64_t wsmod_pass_run_shadows_unsorted(void* queue, int32_t pass, uint32_t mask);

#endif
