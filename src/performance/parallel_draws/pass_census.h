// pass_census - for finding which of the game's render passes take the main thread's time (debug_log_passes)
//
// The game draws its models (and much else) through a render queue: each pass's draw items are sorted, then run
// by FUN_1407c2170(queue, pass, mask), which groups consecutive items with the same handler into batches and calls
// the handler's draw (its descriptor's fourth entry) once per batch. It is called from about 30 places (the scene,
// the shadow map, others). This times each call and counts, from the pass's item list afterwards, the items and
// the runs of items with the same handler, by call site, pass and handler, and logs them every 10 seconds. It
// changes nothing about what is drawn. parallel_draws hooks the runner and hands each call to it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_PASS_CENSUS_H
#define WSMOD_PARALLEL_DRAWS_PASS_CENSUS_H

#include <stdint.h>

/// Call after each call of the runner, on the thread that made it: counts it, and logs every 10 seconds.
///
/// @param site   Where it was called from: the return address, as an RVA.
/// @param queue  The render queue.
/// @param pass   The pass run.
/// @param mask   The mask it was run with.
/// @param ticks  How long the call took, in performance-counter ticks.
void wsmod_pass_census_add(uint32_t site, const void* queue, int32_t pass, uint32_t mask, int64_t ticks);

#endif
