// record_cost.c - adding up and logging what recording costs (see record_cost.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "record_cost.h"

#include "state_maps.h"

#include "../../platform/clock.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdio.h>

/// Logs `cost`'s sums over `elapsed_ms`, then starts it again.
///
/// @param cost        The kind of recording's sums: emptied, keeping its names, flag, and interval.
/// @param elapsed_ms  Milliseconds since the last log.
static void log_and_restart(WSModRecordCost* cost, const uint64_t elapsed_ms) {
    const double loops = (double)cost->loops;
    const double ms = wsmod_clock_ms(1) / loops; // one tick, in milliseconds, per loop
    wsmod_log("parallel_draws: %.0f %s/s, %.0f %s each on %.1f threads; each: state %.3f ms, recording %.3f ms "
              "(threads awake after %.3f ms, the main thread's share %.3f ms, the slowest done after %.3f ms), "
              "playing back %.3f ms%s; constants not handed out: %llu",
              loops * 1000.0 / (double)elapsed_ms, cost->forks, (double)cost->call_count / loops, cost->calls,
              (double)cost->recorders / loops, (double)cost->state_ticks * ms, (double)cost->record_ticks * ms,
              (double)cost->wake_ticks * ms, (double)cost->main_ticks * ms, (double)cost->slowest_ticks * ms,
              (double)cost->play_ticks * ms,
              cost->streamed ? " after the last was recorded (the rest played back while recording)" : "",
              (unsigned long long)cost->failures);
    wsmod_log("parallel_draws: %s, each: the fastest thread done after %.3f ms; state-object maps' lock taken shared "
              "%.1f times, exclusive %.1f times, waited for %.1f times, %.3f ms waiting; game_locks' lock taken %.1f "
              "times, waited for %.1f times, %.3f ms waiting",
              cost->forks, (double)cost->fastest_ticks * ms, (double)cost->maps.shared / loops,
              (double)cost->maps.taken / loops, (double)cost->maps.waited / loops,
              (double)cost->maps.wait_ticks * ms, (double)cost->game.taken / loops, (double)cost->game.waited / loops,
              (double)cost->game.wait_ticks * ms);
    if (cost->turns.taken != 0) {
        wsmod_log("parallel_draws: %s, each: %.1f draws one at a time (ribbons), waited for %.1f times, %.3f ms "
                  "waiting", cost->forks, (double)cost->turns.taken / loops, (double)cost->turns.waited / loops,
                  (double)cost->turns.wait_ticks * ms);
    }
    if (cost->left.asked != 0) {
        wsmod_log("parallel_draws: %s, in all: resources still loading asked for %llu times while recording (%llu "
                  "where the game would have waited, %llu found no room); %llu resources, %llu of them "
                  "finished right after",
                  cost->forks, (unsigned long long)cost->left.asked, (unsigned long long)cost->left.no_limit,
                  (unsigned long long)cost->left.no_room, (unsigned long long)cost->left.resources,
                  (unsigned long long)cost->left.finished);
    }
    char shares[512] = "";
    size_t used = 0;
    for (size_t i = 0; i < WSMOD_MAX_RECORDERS && used < sizeof shares; i++) {
        if (i > 0 && cost->share_calls[i] == 0 && cost->share_ticks[i] == 0) {
            continue; // not used this time (the main thread's is always shown: 0 when it played back as recorded)
        }
        const int written = snprintf(shares + used, sizeof shares - used, "%s%.1f/%.0f/%.3f", used ? ", " : "",
                                     (double)cost->share_calls[i] / loops, (double)cost->share_weight[i] / loops,
                                     (double)cost->share_ticks[i] * ms);
        used += written > 0 ? (size_t)written : sizeof shares;
    }
    wsmod_log("parallel_draws: %s, each thread's share (calls/weight/ms, the main thread's first): %s", cost->forks,
              shares);
    const WSModRecordCost kept = {
            .forks = cost->forks, .calls = cost->calls, .on = cost->on, .interval = cost->interval,
        };
    *cost = kept;
}

/// Adds the fork's step times and shares, takes both locks' costs, and logs when 10 seconds have passed.
void wsmod_record_cost_add(WSModRecordCost* cost, const WSModForkReport* report) {
    if (!cost->on) {
        return;
    }
    cost->loops++;
    cost->call_count += report->calls;
    cost->recorders += report->recorders;
    cost->failures += report->failures;
    cost->state_ticks += report->forked - report->start;
    cost->record_ticks += report->recorded - report->forked;
    cost->play_ticks += report->end - report->recorded;
    cost->streamed += report->streamed;
    int64_t first_awake = report->recorders > 1 ? INT64_MAX : report->forked;
    int64_t last_done = report->forked;
    int64_t first_done = INT64_MAX;
    for (size_t i = 0; i < report->recorders; i++) {
        if (i > 0 && report->began[i] < first_awake) {
            first_awake = report->began[i];
        }
        // played back as recorded, the main thread recorded nothing: neither the fastest nor the slowest
        const bool recorded = i > 0 || !report->streamed;
        if (recorded && report->ended[i] > last_done) {
            last_done = report->ended[i];
        }
        if (recorded && report->ended[i] < first_done) {
            first_done = report->ended[i];
        }
        cost->share_calls[i] += report->shares[i].end - report->shares[i].first;
        cost->share_weight[i] += report->shares[i].weight;
        cost->share_ticks[i] += report->ended[i] - report->began[i];
    }
    cost->wake_ticks += first_awake - report->forked;
    cost->main_ticks += report->ended[0] - report->began[0];
    cost->slowest_ticks += last_done - report->forked;
    cost->fastest_ticks += first_done - report->forked;
    const WSModLockCost maps = wsmod_state_maps_take_cost();
    wsmod_lock_cost_add(&cost->maps, &maps);
    const WSModLockCost game = wsmod_game_locks_take_cost();
    wsmod_lock_cost_add(&cost->game, &game);
    wsmod_lock_cost_add(&cost->turns, &report->turns);
    WSModLeftCost left;
    wsmod_game_locks_take_left(&left);
    cost->left.asked += left.asked;
    cost->left.no_limit += left.no_limit;
    cost->left.no_room += left.no_room;
    cost->left.resources += left.resources;
    cost->left.finished += left.finished;

    uint64_t elapsed_ms;
    if (wsmod_interval_due(&cost->interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        log_and_restart(cost, elapsed_ms);
    }
}
