// render_queue - the main scene's and the shadow map's passes of models and buildings, recorded
//
// The game draws its models (and much else) through a render queue, which its runner (FUN_1407c2170, build 16042) draws
// a pass at a time. This draws three of the passes in the runner's place (game/pass_run), by the call that runs them:
//   - pass 0 of the main scene (returning to RVA 0x360368), whose order is kept;
//   - pass 5 of the main scene (returning to 0x360b6f), what is see-through, whose order is kept too;
//   - pass 0 of the shadow map's view (returning to 0x361395), whose result does not depend on the order of its draws.
// The runner runs with the batches only noted (batches); those that can go on another thread (recordable) are then
// shared out among the recorders by weight, recorded, and played back, and the others are drawn here. Too few to share
// out, or when a listener of d3d11/hooks needs the pass on the immediate context, all are drawn here. Every other pass
// is left to the game. debug_log_passes counts every pass (pass_census) and splits the time of those (pass_pieces).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H
#define WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H

#include "../../platform/hook.h"

/// Call once, from the feature's apply, before installing.
///
/// @return False if the runner or a handler's draw is not the build this knows.
[[nodiscard]] bool wsmod_render_queue_known();

/// Call once, from the feature's apply: adds the handlers' draws to the feature's hooks, which the feature installs as
/// one.
///
/// @param log_cost  debug_log_cost
/// @param census    debug_log_passes
/// @param hooks     The feature's hook list.
void wsmod_render_queue_install(bool log_cost, bool census, WSModHookList* hooks);

/// Call once, from the feature's apply, when those hooks are in place: draws the passes from then on. Without it the
/// hooks change nothing.
///
/// @return False if the runner cannot be hooked, or another feature draws the passes (the reason is logged): the game
///         draws them as before.
[[nodiscard]] bool wsmod_render_queue_start();

#endif
