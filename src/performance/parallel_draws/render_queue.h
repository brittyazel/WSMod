// render_queue - the main scene's model pass, recorded on the recorders
//
// The game draws its models (and much else) through a render queue: FUN_1407c2170(queue, pass, mask) (build 16042)
// sorts a pass's items, groups consecutive items with the same handler into batches and calls the handler's draw
// once per batch. This hooks the runner and six handlers' draws. While the runner draws pass 0 of the main scene
// (the call returning to RVA 0x360368), each batch is only noted, with a copy of its items; after it, when the
// models' batches come in one run, they are shared out among the recorders (by weight: items + 6 a batch, as
// measured), recorded and played back, with the other handlers' batches drawn before and after them here as the
// runner would have. Otherwise, or too few to share out, all are drawn here as before. Each recorder's first batch
// is drawn as the first of its pass, so it sets everything. The shadow map's pass 0 stays on the main thread. With
// debug_log_passes every runner call is counted (pass_census).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H
#define WSMOD_PARALLEL_DRAWS_RENDER_QUEUE_H

/// Call once, from the feature's apply, before installing.
///
/// @return False if the runner or a handler's draw is not the build this knows.
[[nodiscard]] bool wsmod_render_queue_known();

/// Call once, from the feature's apply: hooks the handlers' draws, then the runner.
///
/// @param log_cost  debug_log_cost
/// @param census    debug_log_passes
/// @return False if one cannot be hooked.
[[nodiscard]] bool wsmod_render_queue_install(bool log_cost, bool census);

#endif
