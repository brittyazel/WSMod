// pass_pieces - where a recorded pass's time goes, for debug_log_passes
//
// The check of its handlers, the game's runner and its sort, the batches drawn on the thread that renders, and those
// recorded and played back. (pass_census counts every pass, as a whole.)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_PASS_PIECES_H
#define WSMOD_PARALLEL_DRAWS_PASS_PIECES_H

#include "../../utils/interval.h"

#include <stdint.h>

/// Where a recorded pass's time goes, summed for debug_log_passes (only the thread that renders writes it).
typedef struct {
    uint64_t calls; ///< runs of the pass, recorded or not
    int64_t total_ticks; ///< the whole call of the runner, as the census times it
    int64_t check_ticks; ///< wsmod_batches_handlers_known's walk over the pass's items
    int64_t runner_ticks; ///< the game's runner, noting the batches instead of drawing them (its sort included)
    int64_t sort_ticks; ///< the game's sort of the pass, inside the runner
    uint64_t sorts; ///< calls in which the runner had the pass sorted
    uint64_t batches; ///< batches noted
    uint64_t items; ///< items noted
    int64_t here_ticks; ///< batches drawn here, on the thread that renders (other handlers', and models not recorded)
    uint64_t here_batches;
    uint64_t here_items;
    int64_t fork_ticks; ///< the batches recorded on the recorders and played back
    uint64_t unrecorded; ///< calls drawn as they were (not recordable now, or an unknown handler)
    WSModInterval interval;
} WSModPassPieces;

/// Call after each run of the pass, its pieces added by the caller: adds the whole, and every 10 seconds logs where the
/// time went and starts again.
///
/// @param pieces  The pass's sums.
/// @param site    Where the runner's call returns to, as an RVA, for the log.
/// @param pass    The pass, for the log.
/// @param ticks   The whole call's time, in performance-counter ticks.
void wsmod_pass_pieces_add(WSModPassPieces* pieces, uint32_t site, int32_t pass, int64_t ticks);

#endif
