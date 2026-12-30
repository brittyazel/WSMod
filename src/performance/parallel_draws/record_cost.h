// record_cost - what recording costs, for debug_log_cost
//
// Each kind of recording (the terrain, the main scene, what is see-through, the shadow map) adds up its forks
// (recorders' WSModForkReport) and the cost of the locks the recording threads share (the state-object maps',
// game_locks'), and logs it every 10 seconds: forks a second, calls and threads, the time each step took, each
// thread's share, and the waiting on the locks.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RECORD_COST_H
#define WSMOD_PARALLEL_DRAWS_RECORD_COST_H

#include "game_locks.h"
#include "lock_cost.h"
#include "recorders.h"

#include "../../utils/interval.h"

#include <stdint.h>

/// What one kind of recording added up since its last log line (only the thread that renders writes it).
typedef struct {
    const char* forks; ///< What a fork is, for the log: "terrain loops", "model passes".
    const char* calls; ///< What it records: "tiles", "batches".
    bool on; ///< debug_log_cost
    uint64_t loops;
    uint64_t streamed; ///< Forks played back as they were recorded.
    uint64_t call_count; ///< calls recorded, summed over the loops
    uint64_t recorders; ///< summed over the loops
    uint64_t failures; ///< constants the copies could not hand out
    int64_t state_ticks; ///< reading the immediate context's state and sharing the calls out
    int64_t record_ticks; ///< from waking the threads until all had finished their command lists
    int64_t play_ticks; ///< playing them back
    int64_t wake_ticks; ///< from waking the threads until the first of them started
    int64_t main_ticks; ///< the main thread's own share
    int64_t slowest_ticks; ///< from waking the threads until the slowest finished
    int64_t fastest_ticks; ///< from waking the threads until the fastest finished
    WSModLockCost maps; ///< the state-object maps' lock
    WSModLockCost game; ///< game_locks' lock
    WSModLockCost turns; ///< the draws made one at a time (recorders)
    WSModLeftCost left; ///< loads left to the thread that renders (game_locks)
    uint64_t share_calls[WSMOD_MAX_RECORDERS]; ///< each recorder's calls,
    uint64_t share_weight[WSMOD_MAX_RECORDERS]; ///< their weight,
    int64_t share_ticks[WSMOD_MAX_RECORDERS]; ///< and its recording time, summed over the loops
    WSModInterval interval; ///< the log's
} WSModRecordCost;

/// Call after each fork, on the thread that renders: adds it and what the locks cost meanwhile, and every 10
/// seconds logs the sums and starts again. Does nothing unless `cost->on`.
///
/// @param cost    The kind of recording's sums.
/// @param report  What the fork did.
void wsmod_record_cost_add(WSModRecordCost* cost, const WSModForkReport* report);

#endif
