// work_plan - sharing noted draws out among the recorders, and the sums that go with it. Pure C (host-testable).
//
// The calls noted in one part of the frame (terrain tiles, the batches of a pass) are drawn by the main thread and the
// recording threads, each a run of them in order, as each command list is played back after the one before. This
// works out how many recorders a number of calls is worth, the runs (about as heavy as each other by a weight), and
// what the copies' running counts grew by.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_WORK_PLAN_H
#define WSMOD_PARALLEL_DRAWS_WORK_PLAN_H

#include <stddef.h>
#include <stdint.h>

/// One recorder's run of calls.
typedef struct {
    size_t first; ///< The first call it draws,
    size_t end; ///< and the one after its last.
    uint64_t weight; ///< The calls' weight, summed.
} WSModWorkRange;

/// How much drawing call `index` is, compared with the others.
///
/// @param index    The call.
/// @param context  What the caller passed along with the function.
/// @return Its weight.
typedef uint64_t WSModWorkWeight(size_t index, const void* context);

/// Call to work out how many recorders `count` calls are worth.
///
/// @param count         The calls.
/// @param per_recorder  The fewest calls worth a recorder of its own.
/// @param available     The recorders there are.
/// @return `count / per_recorder` (`count` when `per_recorder` is 0), at most `available`; 1 when either is under
///         2 (not worth sharing out, or nothing to share it with).
[[nodiscard]] size_t wsmod_work_recorders(size_t count, size_t per_recorder, size_t available);

/// Call to share `count` calls out among `recorders` recorders: runs in order, together all the calls, each at
/// least one call, and about as heavy as each other by `weight`.
///
/// @param count      The calls; at least `recorders`.
/// @param recorders  The recorders; at least 1.
/// @param weight     Each call's weight, or nullptr for every call alike.
/// @param context    Passed to `weight`.
/// @param out        Receives `recorders` runs.
void wsmod_work_share(size_t count, size_t recorders, WSModWorkWeight* weight, const void* context,
                      WSModWorkRange* out);

/// Call to add to `growth` how much each of `count` running counts grew from `before` to `now` (unsigned: a count
/// that wrapped past its largest value still grew by the difference).
///
/// @param growth  Added to.
/// @param now     The counts now.
/// @param before  The counts before.
/// @param count   How many there are.
void wsmod_work_add_growth(uint32_t* growth, const uint32_t* now, const uint32_t* before, size_t count);

#endif
