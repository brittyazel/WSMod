// pass_pieces.c - see pass_pieces.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pass_pieces.h"

#include "../../platform/clock.h"
#include "../../platform/log.h"

#include <windows.h>

#include <string.h>

/// The milliseconds a call that `ticks` sum to over `calls` calls.
///
/// @param ticks  The sum, in performance-counter ticks.
/// @param calls  How many calls; 0 gives 0.
/// @return Milliseconds a call.
static double ms_a_call(const int64_t ticks, const uint64_t calls) {
    return calls ? wsmod_clock_ms(ticks) / (double)calls : 0.0;
}

/// Adds up, and logs when the interval is over.
void wsmod_pass_pieces_add(WSModPassPieces* pieces, const uint32_t site, const int32_t pass, const int64_t ticks) {
    pieces->calls++;
    pieces->total_ticks += ticks;
    uint64_t elapsed_ms;
    if (!wsmod_interval_due(&pieces->interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    const uint64_t calls = pieces->calls;
    const uint64_t recorded = calls - pieces->unrecorded;
    const int64_t known = pieces->check_ticks + pieces->runner_ticks + pieces->here_ticks + pieces->fork_ticks;
    wsmod_log("parallel_draws: pass %d from 0x%x, a call (%.0f calls/s, %llu drawn as before): %.3f ms; checking its "
              "handlers %.3f, the game's runner %.3f (%.0f batches of %.0f items noted) of which its sort %.3f (in "
              "%.0f%% of calls), batches drawn here %.3f "
              "(%.0f batches, %.0f items), recorded and played back %.3f, the rest %.3f", pass, site,
              (double)calls * 1000.0 / (double)(elapsed_ms ? elapsed_ms : 1),
              (unsigned long long)pieces->unrecorded, ms_a_call(pieces->total_ticks, calls),
              ms_a_call(pieces->check_ticks, calls), ms_a_call(pieces->runner_ticks, calls),
              recorded ? (double)pieces->batches / (double)recorded : 0.0,
              recorded ? (double)pieces->items / (double)recorded : 0.0, ms_a_call(pieces->sort_ticks, calls),
              100.0 * (double)pieces->sorts / (double)calls,
              ms_a_call(pieces->here_ticks, calls),
              (double)pieces->here_batches / (double)calls, (double)pieces->here_items / (double)calls,
              ms_a_call(pieces->fork_ticks, calls), ms_a_call(pieces->total_ticks - known, calls));
    const WSModInterval interval = pieces->interval;
    memset(pieces, 0, sizeof *pieces);
    pieces->interval = interval;
}
