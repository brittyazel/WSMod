// render_queue - the main scene's and the shadow map's model passes, recorded on the recorders
//
// The game draws its models (and much else) through a render queue: FUN_1407c2170(queue, pass, mask) (build 16042)
// sorts a pass's items, groups consecutive items with the same handler into batches and calls the handler's draw
// once per batch. This hooks the runner and six handlers' draws. While the runner draws a recorded pass, each batch
// is only noted, with a copy of its items; after it, the models' and buildings' batches are shared out among the
// recorders (by weight: items + 6 a batch, 13 for a building's), recorded and played back:
//   - pass 0 of the main scene (the call returning to RVA 0x360368): in the runner's order, each run of the models'
//     and buildings' batches recorded and played back, the other handlers' batches (and a model batch that draws into
//     targets of its own, the model draw's offscreen branch, and a building still being loaded) drawn here in their
//     places between the runs;
//   - pass 0 of the shadow map's view (returning to 0x361395): whose result does not depend on the order of its draws
//     (depth only, the nearest wins), so all its models' and buildings' batches, wherever they are, with the others
//     drawn here first. It is not sorted either: at the runner's sort (FUN_1407c2470, through game/render_sort, which
//     other features share) its list is left as it is, which saves the main thread ~1.1 ms a frame in a city.
// Otherwise, too few to share out, or when a listener needs the pass on the immediate context, all are drawn here as
// before. A batch is given the batch before it (its `previous`) only when that was drawn just before it on the same
// context; otherwise it is drawn as the first of its pass and sets everything. With debug_log_passes every runner
// call is counted (pass_census), and the two recorded passes' time is split into its pieces every 10 seconds: the
// check of their handlers, the game's runner and its sort, the batches drawn here, and the models' recording and
// playback.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H
#define WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H

#include "../../platform/hook.h"

/// Call once, from the feature's apply, before installing.
///
/// @return False if the runner, the sort or a handler's draw is not the build this knows.
[[nodiscard]] bool wsmod_render_queue_known();

/// Call once, from the feature's apply: registers with the render queue's sort (a handler that acts only inside the
/// runner's detour, so harmless if the feature's hooks then fail), and adds the handlers' draws to the feature's hooks,
/// which the feature installs as one.
///
/// @param log_cost  debug_log_cost
/// @param census    debug_log_passes
/// @param hooks     The feature's hook list.
/// @return False if the sort cannot be handled (the reason is logged): nothing is added.
[[nodiscard]] bool wsmod_render_queue_install(bool log_cost, bool census, WSModHookList* hooks);

/// Call once, from the feature's apply, when those hooks are in place: draws the passes from then on. Without it the
/// hooks change nothing.
///
/// @return False if the runner cannot be hooked, or another feature draws the passes (the reason is logged): the game
///         draws them as before.
[[nodiscard]] bool wsmod_render_queue_start();

#endif
